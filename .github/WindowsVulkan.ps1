$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or $env:RUNNER_OS -ne 'Windows') {
    throw 'Only run this setup on a disposable GitHub-hosted Windows runner.'
}

function Get-VerifiedDownload($Url, $Path, $Sha256) {
    curl.exe --fail --location --retry 2 --max-time 120 --silent --show-error --output $Path $Url
    if ($LASTEXITCODE -ne 0 -or (Get-FileHash $Path).Hash -ne $Sha256) {
        throw "Download failed verification: $Url"
    }
}

# Extracting the multi-component SDK with 7-Zip omits the loader import library.
$version = '1.4.363.1'
$installer = Join-Path $env:RUNNER_TEMP 'VulkanSDK.exe'
$sdk = Join-Path $env:RUNNER_TEMP 'VulkanSDK'
Get-VerifiedDownload "https://sdk.lunarg.com/sdk/download/$version/windows/vulkansdk-windows-X64-$version.exe" `
    $installer 'c02932bd9a968b22d404536108adaacac908c081cd6b0113f5bfefc523dd0a6a'
& $installer --root $sdk --accept-licenses --default-answer --confirm-command install
if ($LASTEXITCODE -ne 0) { throw "Vulkan SDK installer failed: $LASTEXITCODE" }
Get-Item "$sdk/Lib/vulkan-1.lib", "$sdk/Bin/glslc.exe"
"VULKAN_SDK=$sdk" >> $env:GITHUB_ENV

# Hosted runners have no physical GPU. Keep Lavapipe isolated from the ZIP.
$mesa = '26.3.1'
$archive = Join-Path $env:RUNNER_TEMP 'mesa.7z'
$driver = Join-Path $env:RUNNER_TEMP 'mesa'
Get-VerifiedDownload "https://github.com/pal1000/mesa-dist-win/releases/download/$mesa/mesa3d-$mesa-release-msvc.7z" `
    $archive '64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1'
7z x $archive "-o$driver" 'x64/lvp_icd.x86_64.json' 'x64/vulkan_lvp.dll'
if ($LASTEXITCODE -ne 0) { throw "Mesa extraction failed: $LASTEXITCODE" }
$manifest = Join-Path $driver 'x64/lvp_icd.x86_64.json'
Get-Item $manifest, "$driver/x64/vulkan_lvp.dll"
# The Windows loader ignores VK_DRIVER_FILES in elevated runner processes.
# Register the verified driver only on this disposable VM, not on players' PCs.
reg.exe add 'HKLM\SOFTWARE\Khronos\Vulkan\Drivers' /v $manifest /t REG_DWORD /d 0 /f
if ($LASTEXITCODE -ne 0) { throw 'Vulkan driver registration failed' }
& "$sdk/Bin/vulkaninfoSDK.exe" --summary
if ($LASTEXITCODE -ne 0) { throw 'No working Vulkan device on the Windows runner' }
