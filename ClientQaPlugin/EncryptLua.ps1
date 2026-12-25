# ============================================================================
# KzBatchLogin Lua 剧本一键加密工具（输出 'KZLE' + 4字节盐 + RC4 密文）
# 与客户端 CreateGUIView.cpp 的 DecryptKzlePayload 算法 100% 字节级对齐
# 不会修改原明文脚本，统一输出到目标发布目录（默认 ..\ClientQaPlugin_Encrypted）
# ============================================================================
param(
    [string]$SourceDir = $PSScriptRoot,
    [string]$OutputDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'ClientQaPlugin_Encrypted')
)

$baseKeyBytes = [System.Text.Encoding]::ASCII.GetBytes('KzQA#2026!LuaKey')
$rng = New-Object System.Security.Cryptography.RNGCryptoServiceProvider

function Invoke-KzleRc4 {
    param(
        [byte[]]$Data,
        [byte[]]$Salt
    )
    $fullKey = New-Object byte[] 20
    [Array]::Copy($baseKeyBytes, 0, $fullKey, 0, 16)
    [Array]::Copy($Salt, 0, $fullKey, 16, 4)

    $S = New-Object byte[] 256
    for ($i = 0; $i -lt 256; $i++) { $S[$i] = [byte]$i }

    $j = 0
    for ($i = 0; $i -lt 256; $i++) {
        $j = ($j + $S[$i] + $fullKey[$i % 20]) -band 0xFF
        $tmp = $S[$i]; $S[$i] = $S[$j]; $S[$j] = $tmp
    }

    $out = New-Object byte[] $Data.Length
    $a = 0; $b = 0
    for ($n = 0; $n -lt $Data.Length; $n++) {
        $a = ($a + 1) -band 0xFF
        $b = ($b + $S[$a]) -band 0xFF
        $tmp = $S[$a]; $S[$a] = $S[$b]; $S[$b] = $tmp
        $kByte = $S[($S[$a] + $S[$b]) -band 0xFF]
        $out[$n] = [byte]($Data[$n] -bxor $kByte)
    }
    return $out
}

if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
}

$luaFiles = Get-ChildItem -Path $SourceDir -Filter '*.lua' -Recurse
$count = 0

foreach ($file in $luaFiles) {
    $relPath = $file.FullName.Substring($SourceDir.Length).TrimStart('\')
    $destPath = Join-Path $OutputDir $relPath
    $destParent = Split-Path $destPath -Parent
    if (-not (Test-Path $destParent)) {
        New-Item -ItemType Directory -Path $destParent -Force | Out-Null
    }

    $rawBytes = [System.IO.File]::ReadAllBytes($file.FullName)
    # 若已经是 KZLE 密文，则直接复制不重复加密
    if ($rawBytes.Length -gt 8 -and $rawBytes[0] -eq 0x4B -and $rawBytes[1] -eq 0x5A -and $rawBytes[2] -eq 0x4C -and $rawBytes[3] -eq 0x45) {
        [System.IO.File]::WriteAllBytes($destPath, $rawBytes)
        Write-Host "[跳过已加密] $relPath"
        continue
    }

    $salt = New-Object byte[] 4
    $rng.GetBytes($salt)
    $cipher = Invoke-KzleRc4 -Data $rawBytes -Salt $salt

    $final = New-Object byte[] (8 + $cipher.Length)
    $final[0] = 0x4B # 'K'
    $final[1] = 0x5A # 'Z'
    $final[2] = 0x4C # 'L'
    $final[3] = 0x45 # 'E'
    [Array]::Copy($salt, 0, $final, 4, 4)
    [Array]::Copy($cipher, 0, $final, 8, $cipher.Length)

    [System.IO.File]::WriteAllBytes($destPath, $final)
    $count++
    Write-Host "[已加密] $relPath  ($($rawBytes.Length) -> $($final.Length) 字节)"
}

Write-Host ""
Write-Host "完成！共加密 $count 个 .lua 脚本，输出目录：$OutputDir"
Write-Host "分发给同事时，把该目录改名为 ClientQaPlugin 放到 KzBatchLogin.exe 同级目录即可。"
