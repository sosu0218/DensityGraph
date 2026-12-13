# DensityGraph — createqmod.ps1
# `qpm s qmod` から呼ばれる。ビルドして、mod.json と libdensitygraph.so を
# zip にまとめて DensityGraph.qmod を作る (.qmod は中身が zip のファイル)。
# HelloSos の createqmod.ps1 と同じ (名前だけ変えた)。
$ErrorActionPreference = "Stop"

& pwsh ./scripts/build.ps1
if ($LASTEXITCODE -ne 0) { throw "ビルドに失敗しました。" }

$so = "./build/libdensitygraph.so"
if (-not (Test-Path $so)) { throw "$so がありません。" }
if (-not (Test-Path "./mod.json")) { throw "mod.json がありません。" }

$qmod = "./DensityGraph.qmod"
if (Test-Path $qmod) { Remove-Item $qmod -Force }

# .qmod は zip。ルートに mod.json と libdensitygraph.so を入れる。
Add-Type -AssemblyName System.IO.Compression.FileSystem
if ($env:TMPDIR) {
    $tmp = Join-Path $env:TMPDIR "densitygraph-qmod"
} else {
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) "densitygraph-qmod"
}
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
New-Item -ItemType Directory -Path $tmp | Out-Null
Copy-Item "./mod.json" (Join-Path $tmp "mod.json")
Copy-Item $so (Join-Path $tmp "libdensitygraph.so")
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    (Resolve-Path $tmp).Path,
    (Join-Path (Resolve-Path ".").Path "DensityGraph.qmod"))
Remove-Item $tmp -Recurse -Force

Write-Host "DensityGraph.qmod ができました。"
