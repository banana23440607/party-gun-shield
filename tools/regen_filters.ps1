# Visual Studioのフォルダ表示(party_gun_shiled.vcxproj.filters)を、プロジェクトのファイル一覧から作り直す。
# フォルダ表示 = 本物のフォルダの形。.h と .cpp は同じフォルダに並ぶ。リポジトリ直下の物(..\shared など)は先頭の ..\ を外す。
# ファイルを足した・動かした後に動かす:
#   powershell -ExecutionPolicy Bypass -File tools/regen_filters.ps1
# フォルダの番号(GUID)は名前から毎回同じ値を作るので、作り直しても差分はファイルの増減の分だけになる
$projDir = Join-Path (Split-Path $PSScriptRoot -Parent) 'party_gun_shiled'
$enc = New-Object System.Text.UTF8Encoding($true)
$vcxPath = Join-Path $projDir 'party_gun_shiled.vcxproj'
$filtersPath = Join-Path $projDir 'party_gun_shiled.vcxproj.filters'

[xml]$vcxXml = [IO.File]::ReadAllText($vcxPath, $enc)
$ns = @{ m = 'http://schemas.microsoft.com/developer/msbuild/2003' }
$items = @()
foreach ($kind in 'ClCompile', 'ClInclude', 'FxCompile')
{
  foreach ($node in (Select-Xml -Xml $vcxXml -XPath "//m:ItemGroup/m:$kind" -Namespace $ns))
  {
    $inc = $node.Node.GetAttribute('Include')
    if ($inc) { $items += [pscustomobject]@{ Kind = $kind; Path = $inc } }
  }
}

# 表示するフォルダ名(直下のファイルは空 = 一番上に出る)
function Get-FilterName([string]$p)
{
  $dirPart = Split-Path $p -Parent
  if ([string]::IsNullOrEmpty($dirPart)) { return '' }
  return ($dirPart -replace '^(\.\.\\)+', '')
}
$filterNames = New-Object 'System.Collections.Generic.SortedSet[string]'
foreach ($it in $items)
{
  $fn = Get-FilterName $it.Path
  while ($fn -ne '') { [void]$filterNames.Add($fn); $fn = Split-Path $fn -Parent }
}

$md5 = [Security.Cryptography.MD5]::Create()
function Get-StableGuid([string]$s) { $hash = $md5.ComputeHash([Text.Encoding]::UTF8.GetBytes("pgs-filter:$s")); return ([guid]::new($hash)).ToString().ToUpper() }

$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('<?xml version="1.0" encoding="utf-8"?>')
[void]$sb.AppendLine('<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">')
[void]$sb.AppendLine('  <!-- Visual Studioのフォルダ表示。本物のフォルダと同じ形(.hと.cppを同じ所に)。tools/regen_filters.ps1 で作り直せる -->')
[void]$sb.AppendLine('  <ItemGroup>')
foreach ($fn in $filterNames)
{
  [void]$sb.AppendLine("    <Filter Include=`"$fn`">")
  [void]$sb.AppendLine("      <UniqueIdentifier>{$(Get-StableGuid $fn)}</UniqueIdentifier>")
  [void]$sb.AppendLine('    </Filter>')
}
[void]$sb.AppendLine('  </ItemGroup>')
foreach ($kind in 'ClCompile', 'ClInclude', 'FxCompile')
{
  [void]$sb.AppendLine('  <ItemGroup>')
  foreach ($it in ($items | Where-Object { $_.Kind -eq $kind } | Sort-Object Path))
  {
    $fn = Get-FilterName $it.Path
    if ($fn -eq '') { [void]$sb.AppendLine("    <$kind Include=`"$($it.Path)`" />"); continue }
    [void]$sb.AppendLine("    <$kind Include=`"$($it.Path)`">")
    [void]$sb.AppendLine("      <Filter>$fn</Filter>")
    [void]$sb.AppendLine("    </$kind>")
  }
  [void]$sb.AppendLine('  </ItemGroup>')
}
[void]$sb.AppendLine('</Project>')
[IO.File]::WriteAllText($filtersPath, $sb.ToString().Replace("`r`n", "`n").Replace("`n", "`r`n"), $enc)
"filters: $($filterNames.Count) folders, $($items.Count) files"
