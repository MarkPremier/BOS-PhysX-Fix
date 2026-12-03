#Requires -Version 5.1
<#
.SYNOPSIS
Gives the flamethrower and fire grenade the always-on red-orange glow seen in the AGEIA videos.

.DESCRIPTION
The fire glow layer (LAYER_HUB in FluidRender.fx) scales each sprite by particle age, measured
against a fixed FluidLife of 4 s. Fire particles start with 5 s of life, so a particle's glow has
zero size for about its first second and only fluid at rest glows. This script adds a
LAYER_HUB_FIRE_RIM technique that draws the glow from the nozzle on, plus a red rim pass. It
points the flamethrower (bostest2.fef) and fire grenade (bostest23.fef) at it through a new
bostest2_flame_rim.fef. Acid and gas are not changed.

Run it again to update. -Uninstall removes the changes. The first run keeps copies of the
original files with the extension .before-flame-glow.
#>
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)]
    [string]$InstallRoot,

    [ValidateSet('Both', 'BetOnSoldier', 'BloodOfSahara')]
    [string]$Game = 'Both',

    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $InstallRoot).ProviderPath

$fluidDirs = @()
if ($Game -in 'Both', 'BetOnSoldier') {
    $fluidDirs += Join-Path $root 'Bet on soldier\Mods\BoS\fluids'
}
if ($Game -in 'Both', 'BloodOfSahara') {
    $fluidDirs += Join-Path $root 'Blood of Sahara\Mods\Bos_AddOn1\fluids'
}

if (Get-Process -Name BoS -ErrorAction SilentlyContinue) {
    throw 'Close the running Bet on Soldier game before changing its fluid files.'
}

$beginMarker = '// BOS-PhysX-Fix flame glow begin'
$endMarker = '// BOS-PhysX-Fix flame glow end'
$block = @'
// BOS-PhysX-Fix flame glow begin
// Glow size relative to LAYER_HUB at full age (3), and the colour of the red rim pass.
#define FLAME_GLOW_SIZE 3.5
#define FLAME_RIM_COLOR float3(0.55, 0.07, 0.012)

// LAYER_HUB sizing without the age ramp. LifeScale and ComputePosition compare particle life
// with the constant FluidLife (4 s), so with 5 s fire particles the glow had zero size for
// about one second and the flying stream never glowed.
VS_OUTPUT BillboardVertexShaderGlow(VS_INPUT In)
{
  VS_OUTPUT Out = (VS_OUTPUT)0;

  // An age past the ramp keeps the sprite on the particle (no lerp from the emitter).
  float4 pos = ComputePosition(In.Pos, FluidLife - 1);

  Out.Pos       = mul(pos,proj);

  float ds = (In.TexCoord0.x - DensityStart)*DensityScale;
  float d = max(DensityMin, exp(DensitySize - ds));

  Out.Diffuse   = SpriteColor;
  Out.Diffuse.w = 1;

  Out.p_size    = FLAME_GLOW_SIZE*FluidScale*ScreenScale*min(d*(1.0/pos.z),512);

  return Out;
}

float4 BillboardPixelShaderFlameRim(VS_OUTPUT In) : COLOR
{
    // Use the flare's warm pixels so mip filtering preserves the rim on small sprites.
    float3 flare = tex2D(Sampler0, In.TexCoord0).rgb;
    float intensity = dot(flare, float3(0.299, 0.587, 0.114));
    float warm = smoothstep(0.008, 0.055, flare.r - flare.b);
    float rim = warm * (1.0 - smoothstep(0.60, 0.65, intensity));
    return float4(rim * FLAME_RIM_COLOR, 1.0);
}

technique LAYER_HUB_FIRE_RIM
{
  pass P0
  {
    AlphaBlendEnable  = true;
    SrcBlend          = DESTCOLOR;
    DestBlend         = SRCCOLOR;
    ZWriteEnable      = false;
    PointSpriteEnable = TRUE;

    CullMode          = NONE;
    ZEnable           = true;
    ZFunc             = LESSEQUAL;
    AlphaTestEnable   = false;
    AlphaRef          = 0;
    AlphaFunc         = GREATER;

    VertexShader = compile vs_2_0 BillboardVertexShaderGlow();
    PixelShader  = compile ps_2_0 BillboardPixelShaderHubert();
  }
  pass P1
  {
    AlphaBlendEnable  = true;
    SrcBlend          = ONE;
    DestBlend         = INVSRCCOLOR;
    ZWriteEnable      = false;
    PointSpriteEnable = TRUE;

    CullMode          = NONE;
    ZEnable           = true;
    ZFunc             = LESSEQUAL;
    AlphaTestEnable   = false;
    AlphaRef          = 0;
    AlphaFunc         = GREATER;

    VertexShader = compile vs_2_0 BillboardVertexShaderGlow();
    PixelShader  = compile ps_2_0 BillboardPixelShaderFlameRim();
  }
}
// BOS-PhysX-Fix flame glow end

'@

# Round-trip the game's bytes and mixed line endings unchanged.
$encoding = [Text.Encoding]::GetEncoding(28591)
function Read-GameFile([string]$Path) {
    $encoding.GetString([IO.File]::ReadAllBytes($Path))
}

$blockPattern = '(?s)' + [regex]::Escape($beginMarker) + '.*?' + [regex]::Escape($endMarker) + '\r?\n?'
$postPassPattern = '(?m)^([ \t]*Psf_PostPass[ \t]+)bostest2_(glow1|flame_rim)\.fef'

$updates = @()
$removals = @()
foreach ($dir in $fluidDirs) {
    $shaderPath = Join-Path $dir 'FluidRender.fx'
    $glowPath = Join-Path $dir 'bostest2_glow1.fef'
    $rimPath = Join-Path $dir 'bostest2_flame_rim.fef'
    foreach ($path in $shaderPath, $glowPath) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
            throw "Missing $path"
        }
    }

    $shader = Read-GameFile $shaderPath
    $clean = [regex]::Replace($shader, $blockPattern, '')
    if ($clean -match 'LAYER_HUB_FIRE_RIM') {
        throw "$shaderPath already has another LAYER_HUB_FIRE_RIM technique. Restore the original FluidRender.fx first."
    }
    if ($Uninstall) {
        $newShader = $clean
    } else {
        $anchor = [regex]::Match($clean, '(?m)^technique LAYER1\r?$')
        if (-not $anchor.Success) {
            throw "Could not find technique LAYER1 in $shaderPath"
        }
        $newline = if ($anchor.Value.EndsWith("`r")) { "`r`n" } else { "`n" }
        $text = ($block -replace '\r?\n', $newline)
        $newShader = $clean.Insert($anchor.Index, $text)
    }
    $updates += [pscustomobject]@{ Path = $shaderPath; Old = $shader; New = $newShader }

    $target = if ($Uninstall) { 'glow1' } else { 'flame_rim' }
    foreach ($name in 'bostest2.fef', 'bostest23.fef') {
        $path = Join-Path $dir $name
        $old = Read-GameFile $path
        if ([regex]::Matches($old, $postPassPattern).Count -ne 1) {
            throw "Expected one bostest2 post pass in $path"
        }
        $new = [regex]::Replace($old, $postPassPattern, '${1}bostest2_' + $target + '.fef')
        $updates += [pscustomobject]@{ Path = $path; Old = $old; New = $new }
    }

    if ($Uninstall) {
        if (Test-Path -LiteralPath $rimPath -PathType Leaf) {
            $removals += $rimPath
        }
    } else {
        $glow = Read-GameFile $glowPath
        $rim = $glow.Replace('Psf_FluidBegin bostest2_glow1.fef', 'Psf_FluidBegin bostest2_flame_rim.fef')
        $rim = $rim.Replace('"FluidRender.fx->LAYER_HUB"', '"FluidRender.fx->LAYER_HUB_FIRE_RIM"')
        if ($rim -notmatch 'LAYER_HUB_FIRE_RIM') {
            throw "Could not find the LAYER_HUB sprite shader in $glowPath"
        }
        $old = if (Test-Path -LiteralPath $rimPath -PathType Leaf) { Read-GameFile $rimPath } else { $null }
        $updates += [pscustomobject]@{ Path = $rimPath; Old = $old; New = $rim }
    }
}

$action = if ($Uninstall) { 'Remove the flame glow' } else { 'Install the flame glow' }
foreach ($update in $updates) {
    if ($update.New -ceq $update.Old) {
        continue
    }
    if ($PSCmdlet.ShouldProcess($update.Path, $action)) {
        $backup = $update.Path + '.before-flame-glow'
        if ($null -ne $update.Old -and -not (Test-Path -LiteralPath $backup -PathType Leaf)) {
            [IO.File]::Copy($update.Path, $backup)
        }
        [IO.File]::WriteAllBytes($update.Path, $encoding.GetBytes($update.New))
        Write-Output "Updated $($update.Path)"
    }
}
foreach ($path in $removals) {
    if ($PSCmdlet.ShouldProcess($path, $action)) {
        [IO.File]::Delete($path)
        Write-Output "Removed $path"
    }
}
