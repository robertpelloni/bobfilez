#include "fo/providers/ocr_tesseract.hpp"
#include <iostream>

#ifdef FO_HAVE_TESSERACT
#include <tesseract/baseapi.h>
#include <leptonica/allheaders.h>
#endif

namespace fo::providers {

std::optional<fo::core::OCRResult> TesseractOCRProvider::recognize(const std::filesystem::path& image_path, const std::string& lang) {
#ifdef FO_HAVE_TESSERACT
    tesseract::TessBaseAPI api;
    // Initialize tesseract-ocr with English, without specifying tessdata path
    if (api.Init(NULL, lang.c_str())) {
        std::cerr << "Could not initialize tesseract.\n";
        return std::nullopt;
    }

    // Open input image with leptonica library
    Pix *image = pixRead(image_path.string().c_str());
    if (!image) {
        std::cerr << "Could not read image: " << image_path << "\n";
        return std::nullopt;
    }

    api.SetImage(image);
    
    // Get OCR result
    char* outText = api.GetUTF8Text();
    
    fo::core::OCRResult result;
    if (outText) {
        result.text = std::string(outText);
        result.confidence = api.MeanTextConf() / 100.0f;
        result.lang = lang;
        delete [] outText;
    }

    pixDestroy(&image);
    api.End();

    return result;
#else
    (void)image_path; (void)lang;
    std::cerr << "Tesseract support not compiled in. Please install tesseract via vcpkg and rebuild.\n";
    return std::nullopt;
#endif
}

std::vector<fo::core::OCRBoundingBox> TesseractOCRProvider::recognize_detailed(const std::filesystem::path& image_path, const std::string& lang) {
#ifdef FO_HAVE_TESSERACT
    // Detailed bounding box extraction using Tesseract's ResultIterator.
    // Each recognized word gets its bounding box in image coordinates.
    std::vector<fo::core::OCRBoundingBox> results;
    tesseract::TessBaseAPI api;
    if (api.Init(nullptr, lang.empty() ? "eng" : lang.c_str()) != 0) {
        return results;
    }
    // Load image via Leptonica (Tesseract's native image library)
    PIX* pix = pixRead(image_path.string().c_str());
    if (!pix) {
        api.End();
        return results;
    }
    api.SetImage(pix);
    api.Recognize(nullptr);
    tesseract::ResultIterator* ri = api.GetIterator();
    tesseract::PageIteratorLevel level = tesseract::RIL_WORD;
    if (ri) {
        do {
            const char* word = ri->GetUTF8Text(level);
            if (word) {
                int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
                float conf = ri->Confidence(level);
                ri->BoundingBox(level, &x1, &y1, &x2, &y2);
                fo::core::OCRBoundingBox box;
                box.text = word;
                box.x = x1; box.y = y1;
                box.width = x2 - x1; box.height = y2 - y1;
                box.confidence = conf;
                results.push_back(box);
                delete[] word;
            }
        } while (ri->Next(level));
        delete ri;
    }
    pixDestroy(&pix);
    api.End();
    return results;
#else
    (void)image_path; (void)lang;
    return {};
#endif
}

} // namespace fo::providers
