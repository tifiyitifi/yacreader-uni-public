param(
    [string]$Destination = (Join-Path $PSScriptRoot "models")
)

$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $Destination | Out-Null

$models = @(
    @{
        Name = "ch_PP-OCRv5_mobile_det.onnx"
        Size = 4819576
        Sha256 = "4d97c44a20d30a81aad087d6a396b08f786c4635742afc391f6621f5c6ae78ae"
        Urls = @(
            "https://huggingface.co/pitapo/rapidocr/resolve/main/onnx/PP-OCRv5/det/ch_PP-OCRv5_mobile_det.onnx",
            "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/onnx/PP-OCRv5/det/ch_PP-OCRv5_mobile_det.onnx"
        )
    },
    @{
        Name = "ch_PP-LCNet_x0_25_textline_ori_cls_mobile.onnx"
        Size = 1018508
        Sha256 = "54379ae5174d026780215fc748a7f31910dee36818e63d49e17dc598ecc82df7"
        Urls = @(
            "https://huggingface.co/pitapo/rapidocr/resolve/main/onnx/PP-OCRv5/cls/ch_PP-LCNet_x0_25_textline_ori_cls_mobile.onnx",
            "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/onnx/PP-OCRv5/cls/ch_PP-LCNet_x0_25_textline_ori_cls_mobile.onnx"
        )
    },
    @{
        Name = "ch_PP-OCRv5_rec_server.onnx"
        Size = 84577022
        Sha256 = "e09385400eaaaef34ceff54aeb7c4f0f1fe014c27fa8b9905d4709b65746562a"
        Urls = @(
            "https://huggingface.co/pitapo/rapidocr/resolve/main/onnx/PP-OCRv5/rec/ch_PP-OCRv5_rec_server_infer.onnx",
            "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/onnx/PP-OCRv5/rec/ch_PP-OCRv5_rec_server.onnx"
        )
    },
    @{
        Name = "ch_PP-OCRv5_rec_mobile_infer.onnx"
        Size = 16631306
        Sha256 = "5825fc7ebf84ae7a412be049820b4d86d77620f204a041697b0494669b1742c5"
        Urls = @(
            "https://huggingface.co/pitapo/rapidocr/resolve/main/onnx/PP-OCRv5/rec/ch_PP-OCRv5_rec_mobile_infer.onnx",
            "https://www.modelscope.cn/models/RapidAI/RapidOCR/resolve/v3.10.0/onnx/PP-OCRv5/rec/ch_PP-OCRv5_rec_mobile_infer.onnx"
        )
    }
)

function Get-Sha256([string]$Path) {
    $line = (certutil -hashfile $Path SHA256 | Select-Object -Index 1)
    return ($line.Trim() -replace ' ', '').ToLowerInvariant()
}

foreach ($model in $models) {
    $target = Join-Path $Destination $model.Name
    if ((Test-Path $target) -and ((Get-Item $target).Length -eq $model.Size)) {
        $hash = Get-Sha256 $target
        if ($hash -eq $model.Sha256) {
            Write-Output "ok      $($model.Name)"
            continue
        }
        Write-Output "stale   $($model.Name)"
        Remove-Item $target -Force
    }

    $temporary = "$target.part"
    $downloaded = $false
    foreach ($url in $model.Urls) {
        Write-Output "fetch   $($model.Name)"
        & curl.exe -sSL --retry 10 --retry-all-errors --retry-delay 2 -o $temporary $url
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $temporary)) {
            continue
        }
        if ((Get-Item $temporary).Length -eq $model.Size) {
            $hash = Get-Sha256 $temporary
            if ($hash -eq $model.Sha256) {
                Move-Item $temporary $target -Force
                $downloaded = $true
                break
            }
            Write-Output "hash    $($model.Name): $hash"
        } else {
            Write-Output "size    $($model.Name): $((Get-Item $temporary).Length)"
        }
        Remove-Item $temporary -Force -ErrorAction SilentlyContinue
    }

    if (-not $downloaded) {
        throw "could not fetch $($model.Name)"
    }
    Write-Output "ok      $($model.Name)"
}
