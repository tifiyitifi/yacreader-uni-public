# OCR runtime

Everything in this directory is copied to `<build>/bin/ocr` by the
`yacreader-ocr` POST_BUILD step. The worker looks for `ocr/RapidOCR.dll` and
`ocr/models/*.onnx` next to itself.

## Files

| File | Source | License |
|---|---|---|
| `RapidOCR.dll` | rebuilt from [RapidOCR-dll 1.3.0](https://github.com/lwtw123456/RapidOCR-dll) against the official dynamic ONNX Runtime | MIT |
| `onnxruntime.dll` | [ONNX Runtime 1.24.4 win-x64](https://github.com/microsoft/onnxruntime/releases/tag/v1.24.4) | MIT |
| `models/ch_PP-OCRv5_mobile_det.onnx` | RapidAI PP-OCRv5 | Apache-2.0 |
| `models/ch_PP-LCNet_x0_25_textline_ori_cls_mobile.onnx` | RapidAI PP-OCRv5 | Apache-2.0 |
| `models/ch_PP-OCRv5_rec_server.onnx` | RapidAI PP-OCRv5 | Apache-2.0 |
| `models/ch_PP-OCRv5_rec_mobile_infer.onnx` | RapidAI PP-OCRv5 (fallback) | Apache-2.0 |
| `opencc/*.txt` | [OpenCC dictionaries](https://github.com/BYVoid/OpenCC/tree/master/data/dictionary) | Apache-2.0 |

`RapidOCR.dll` **must stay paired with `onnxruntime.dll` 1.24.4**. The release
DLL embeds a reduced static ONNX Runtime that cannot run the server recognizer
(`AveragePool(10)` / `Sigmoid(6)`); see
`../../.ai_tmp/build-knowledge/ocr-engine-prototype.md` on the development
machine. Replacing ONNX Runtime requires re-running the vertical-Chinese sample
pages.

## Models

The ONNX files are not tracked in git. Fetch and verify them with:

```powershell
powershell -ExecutionPolicy Bypass -File fetch-models.ps1
```

The script writes `.part` files, checks SHA-256 with `certutil` and only then
renames them into `models/`. `manifest.json` lists the same hashes. It also lists the optional English,
Japanese and Traditional-Chinese recognizers; the model manager downloads them
into the user model directory on demand, so they are not part of the portable
package.
