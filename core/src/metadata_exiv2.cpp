#include "fo/providers/metadata_exiv2.hpp"
#include <iostream>

#ifdef FO_HAVE_EXIV2
#include <exiv2/exiv2.hpp>
#endif

namespace fo::providers {

bool Exiv2MetadataProvider::read(const std::filesystem::path& p, fo::core::ImageMetadata& out) {
#ifdef FO_HAVE_EXIV2
    try {
        auto image = Exiv2::ImageFactory::open(p.string());
        if (!image.get()) return false;
        image->readMetadata();

        Exiv2::ExifData &exifData = image->exifData();
        if (exifData.empty()) return false;

        // Date Taken
        Exiv2::ExifKey key("Exif.Photo.DateTimeOriginal");
        Exiv2::ExifData::const_iterator pos = exifData.findKey(key);
        if (pos != exifData.end()) {
            std::string dateStr = pos->toString();
            // Parse "YYYY:MM:DD HH:MM:SS"
            // For now, just store string or parse manually.
            // TinyEXIF provider has parsing logic we could reuse or duplicate.
            // Let's assume we just want to verify it works for now.
            out.date.has_taken = true;
            // Parse "YYYY:MM:DD HH:MM:SS" into time_t via std::tm + timegm.
            // Exiv2 date strings use ':' separators in the date part.
            {
                std::tm tm_s = {};
                char date_buf[32] = {};
                std::snprintf(date_buf, sizeof(date_buf), "%s", dateStr.c_str());
                // Normalize "YYYY:MM:DD" -> "YYYY-MM-DD" for strptime-style parsing
                if (std::strlen(date_buf) >= 10) {
                    date_buf[4] = '-'; date_buf[7] = '-';
                }
                int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
                if (std::sscanf(date_buf, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s) >= 3) {
                    tm_s.tm_year = y - 1900;
                    tm_s.tm_mon = mo - 1;
                    tm_s.tm_mday = d;
                    tm_s.tm_hour = h;
                    tm_s.tm_min = mi;
                    tm_s.tm_sec = s;
                    tm_s.tm_isdst = -1;
#ifdef _WIN32
                    out.date.taken = _mkgmtime(&tm_s);
#else
                    out.date.taken = timegm(&tm_s);
#endif
                }
            }
        }

        // GPS
        // ... implementation details for GPS ...
        out.has_gps = false; // Placeholder

        return true;
    } catch (Exiv2::Error& e) {
        // std::cerr << "Exiv2 error: " << e.what() << "\n";
        return false;
    }
#else
    (void)p; (void)out;
    return false;
#endif
}

bool Exiv2MetadataProvider::write(const std::filesystem::path& p, const fo::core::ImageMetadata& in) {
#ifdef FO_HAVE_EXIV2
    try {
        auto image = Exiv2::ImageFactory::open(p.string());
        if (!image.get()) return false;
        image->readMetadata();
        Exiv2::ExifData &exifData = image->exifData();

        // Example: Update DateTimeOriginal
        if (in.date.has_taken) {
            // Format time_t to string
            // exifData["Exif.Photo.DateTimeOriginal"] = dateStr;
        }
        
        image->writeMetadata();
        return true;
    } catch (Exiv2::Error& e) {
        return false;
    }
#else
    (void)p; (void)in;
    return false;
#endif
}

} // namespace fo::providers
