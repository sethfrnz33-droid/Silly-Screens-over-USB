# First-party native callback built from NativeCallback.c with clang/lld.
# x64 only; no imported DLLs or runtime dependencies.
# Rebuild: clang --target=x86_64-pc-windows-msvc -std=c11 -Wall -Wextra -Werror -O2 -ffreestanding -fno-stack-protector -c NativeCallback.c -o NativeCallback.obj
# lld-link /dll /noentry /nodefaultlib /machine:x64 /dynamicbase /nxcompat /highentropyva /timestamp:0 /out:SillyScreensNativeCallback.dll NativeCallback.obj
# Retain the verified binary as compressed text so git pull works without a local C++ SDK.
$ErrorActionPreference='Stop'
$encoded='H4sIAAAAAAAAA/ONqmBgZGBgYGFABQ4MhEEFEPPJ7+Jj2MJ5VnEHo89ZxZCMzGKFgqL89KLEXIXkxLy8/BKFpFSFotI8hcw8BRf/YIXc/JRUPRUGhgBXBoaUNiYU8z4wKClwM/ExMICEkaUEwGQDI4wNlGODSsFoBgOEJ5gYEhhhmmAUJh/KVGBgSCXCr7QCeiWpFSVAuhHmIJC/0SJDgYEhQa8oJbEkEepWBag6NlR1DsRF2ygYBXDg23qgpNrwgG/ryZJMfnkHBkf+7TyOaUBeZJpjp48DC5Dv48gEEjAFC7CBBVhAAhpgAQ7bP8DMVqIAFmcDicuAxbk8mg+wvN7w/8Br/uYDTK+5dvwHKnvN3HyAufNAmuNxFwdgInfsFDh8ZhQMJEBOCxoKDOC6AIbdgXxvIPYH4uDMnJzK4OSi1NS8Yr/EksyyVOfEnJykxORsvZScHHDRFagAMgRZoXNRamJJagp9U/QoIAUAAGYUQWEACAAA'
$expected='537d578884d38b65d84f70aef3f8a67f46006b2cd883a28b581fa40a7f75a43a'
$inputStream=[IO.MemoryStream]::new([Convert]::FromBase64String($encoded))
$gzip=[IO.Compression.GZipStream]::new($inputStream,[IO.Compression.CompressionMode]::Decompress)
$outputStream=[IO.MemoryStream]::new()
try{$gzip.CopyTo($outputStream);$bytes=$outputStream.ToArray()}finally{$gzip.Dispose();$inputStream.Dispose();$outputStream.Dispose()}
$hash=[Security.Cryptography.SHA256]::Create()
try{$actual=[BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-','').ToLowerInvariant()}finally{$hash.Dispose()}
if($actual -ne $expected -or $bytes.Length -ne 2048){throw 'Native callback binary failed SHA-256/length validation.'}
[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'SillyScreensNativeCallback.dll'),$bytes)
