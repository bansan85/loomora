// JSON nail lists: an array of objects, or an object whose "nails" member is that array. Read as a
// stream (RapidJSON SAX), so a 100,000-nail list is never held as a document.
#include "nails_io/nails_io.hpp"

#include <rapidjson/cursorstreamwrapper.h>
#include <rapidjson/error/en.h>
#include <rapidjson/memorystream.h>
#include <rapidjson/reader.h>

namespace loomora {
namespace nails_io {

namespace {

typedef rapidjson::CursorStreamWrapper<rapidjson::MemoryStream> Stream;

enum Field { kNone, kId, kX, kY, kDiameter, kLabel, kKind, kOther };

class Handler : public rapidjson::BaseReaderHandler<rapidjson::UTF8<>, Handler> {
  public:
    Handler(Collector &c, const Stream &stream)
        : c_(c), stream_(stream), depth_(0), top_object_(false), want_nails_(false), nails_level_(0),
          in_array_(false), in_nail_(false), inner_(0), field_(kOther), bad_(false), row_(0), line_(1),
          has_x_(false), has_y_(false), has_id_(false), halted_(false) {}

    bool halted() const { return halted_; }

    bool Null() { return value_error("a null"); }
    bool Bool(bool) { return value_error("a boolean"); }
    bool Int(int v) { return number(static_cast<double>(v), v >= 0, static_cast<std::uint64_t>(v)); }
    bool Uint(unsigned v) { return number(static_cast<double>(v), true, v); }
    bool Int64(std::int64_t v) { return number(static_cast<double>(v), v >= 0, static_cast<std::uint64_t>(v)); }
    bool Uint64(std::uint64_t v) { return number(static_cast<double>(v), true, v); }
    bool Double(double v) {
        const bool integral = v >= 0 && v <= 4294967295.0 && v == static_cast<double>(static_cast<std::uint32_t>(v));
        return number(v, integral, integral ? static_cast<std::uint64_t>(v) : 0);
    }

    bool String(const char *s, rapidjson::SizeType n, bool) {
        if (!in_nail_ || inner_ != 0)
            return outside_scalar();
        if (bad_)
            return true;
        const std::string text(s, n);
        if (field_ == kLabel) {
            if (check_label(c_, line_, text))
                nail_.label = text;
            else
                bad_ = true;
        } else if (field_ == kKind) {
            if (!parse_kind(text.data(), text.data() + text.size(), nail_.kind)) {
                fail_nail("nails.value", "the kind '" + text + "' is not boundary, exclusion_boundary or interior");
            }
        } else if (field_ == kId || field_ == kX || field_ == kY || field_ == kDiameter) {
            fail_nail("nails.number", std::string(name()) + " must be a number, found a string");
        }
        return !c_.stopped();
    }

    bool Key(const char *s, rapidjson::SizeType n, bool) {
        const std::string key(s, n);
        if (in_nail_ && inner_ == 0) {
            field_ = key == "id" ? kId
                     : key == "x" ? kX
                     : key == "y" ? kY
                     : key == "diameter" ? kDiameter
                     : key == "label" ? kLabel
                     : key == "kind" ? kKind
                                     : kOther;
        } else if (!in_nail_ && top_object_ && depth_ == 1) {
            want_nails_ = key == "nails";
        }
        return true;
    }

    bool StartObject() {
        if (in_nail_) {
            ++inner_;
            ++depth_;
            return true;
        }
        if (depth_ == 0) {
            top_object_ = true;
            ++depth_;
            return true;
        }
        if (in_array_ && depth_ == nails_level_) {
            in_nail_ = true;
            inner_ = 0;
            bad_ = false;
            line_ = stream_.GetLine();
            nail_ = Nail();
            nail_.diameter = kDefaultDiameterMm;
            has_x_ = has_y_ = has_id_ = false;
            field_ = kNone;
            ++depth_;
            return true;
        }
        ++depth_; // an object member of the container that is not the list: skipped
        return true;
    }

    bool EndObject(rapidjson::SizeType) {
        --depth_;
        if (in_nail_) {
            if (inner_ > 0) {
                --inner_;
                return true;
            }
            in_nail_ = false;
            finish_nail();
            ++row_;
            return !c_.stopped();
        }
        return true;
    }

    bool StartArray() {
        if (in_nail_) {
            ++inner_;
            ++depth_;
            return true;
        }
        if (in_array_ && depth_ == nails_level_)
            return element_error("an array");
        if (!in_array_ && ((depth_ == 0) || (top_object_ && depth_ == 1 && want_nails_))) {
            in_array_ = true;
            nails_level_ = depth_ + 1;
            want_nails_ = false;
        }
        ++depth_;
        return true;
    }

    bool EndArray(rapidjson::SizeType) {
        --depth_;
        if (in_nail_) {
            --inner_;
            return true;
        }
        if (in_array_ && depth_ == nails_level_ - 1)
            in_array_ = false;
        return true;
    }

  private:
    const char *name() const {
        switch (field_) {
        case kId: return "id";
        case kX: return "x";
        case kY: return "y";
        case kDiameter: return "diameter";
        default: return "the value";
        }
    }

    void fail_nail(const char *code, const std::string &what) {
        if (bad_)
            return;
        bad_ = true;
        c_.error(line_, code, what);
    }

    // A scalar that is not a member value of a nail: an element of the list, or the whole text.
    bool outside_scalar() {
        if (in_array_ && depth_ == nails_level_)
            return element_error("a scalar");
        if (depth_ == 0) {
            c_.error(stream_.GetLine(), "nails.syntax", "the text must be an array of nails or an object with a nails array");
            halted_ = true;
            return false;
        }
        return true; // a member of the container that is not the list
    }

    bool element_error(const char *what) {
        c_.error(stream_.GetLine(), "nails.syntax", std::string("each element of the nail list must be an object, found ") + what);
        halted_ = true;
        return false;
    }

    bool value_error(const char *what) {
        if (!in_nail_ || inner_ != 0)
            return outside_scalar();
        if (!bad_ && field_ != kLabel && field_ != kKind && field_ != kOther && field_ != kNone)
            fail_nail("nails.number", std::string(name()) + " must be a number, found " + what);
        else if (!bad_ && (field_ == kLabel || field_ == kKind))
            fail_nail("nails.value", std::string(field_ == kLabel ? "the label" : "the kind") + " must be a string");
        return !c_.stopped();
    }

    bool number(double v, bool integral, std::uint64_t u) {
        if (!in_nail_ || inner_ != 0)
            return outside_scalar();
        if (bad_)
            return true;
        switch (field_) {
        case kId:
            if (!integral || u > 0xFFFFFFFFull)
                fail_nail("nails.number", "id must be an integer from 0 to 4294967295");
            else {
                nail_.id = static_cast<std::uint32_t>(u);
                has_id_ = true;
            }
            break;
        case kX:
        case kY:
        case kDiameter:
            if (!(v >= -1.7976931348623157e308 && v <= 1.7976931348623157e308)) {
                fail_nail("nails.not_finite", std::string(name()) + " is not a finite number");
            } else if (field_ == kX) {
                nail_.x = v;
                has_x_ = true;
            } else if (field_ == kY) {
                nail_.y = v;
                has_y_ = true;
            } else if (!(v > 0)) {
                fail_nail("nails.value", "the diameter must be greater than 0");
            } else {
                nail_.diameter = v;
            }
            break;
        case kLabel: fail_nail("nails.value", "the label must be a string"); break;
        case kKind: fail_nail("nails.value", "the kind must be a string"); break;
        default: break;
        }
        return !c_.stopped();
    }

    void finish_nail() {
        if (bad_)
            return;
        if (!has_x_ || !has_y_) {
            c_.error(line_, "nails.column", std::string("the nail has no ") + (has_x_ ? "y" : "x") + " member");
            return;
        }
        if (!has_id_)
            nail_.id = static_cast<std::uint32_t>(row_);
        c_.add(line_, nail_);
    }

    Collector &c_;
    const Stream &stream_;
    int depth_;
    bool top_object_, want_nails_;
    int nails_level_;
    bool in_array_, in_nail_;
    int inner_;
    Field field_;
    bool bad_;
    std::uint64_t row_;
    std::size_t line_;
    Nail nail_;
    bool has_x_, has_y_, has_id_;
    bool halted_;
};

} // namespace

void import_json(const char *data, std::size_t len, Collector &c) {
    rapidjson::MemoryStream memory(data, len);
    Stream stream(memory);
    Handler handler(c, stream);
    rapidjson::Reader reader;
    const rapidjson::ParseResult result =
        reader.Parse<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag |
                     rapidjson::kParseValidateEncodingFlag | rapidjson::kParseNanAndInfFlag>(stream, handler);
    if (!result.IsError() || handler.halted() || c.stopped())
        return;
    if (result.Code() == rapidjson::kParseErrorTermination)
        return;
    LineCounter lines(data, len);
    const std::size_t line = lines.line_at(result.Offset());
    switch (result.Code()) {
    case rapidjson::kParseErrorNumberTooBig:
        c.error(line, "nails.not_finite", "a number is out of the range of a double");
        break;
    case rapidjson::kParseErrorStringInvalidEncoding:
        c.error(line, "nails.encoding", "a string is not valid UTF-8");
        break;
    default:
        c.error(line, "nails.syntax", std::string("invalid JSON: ") + rapidjson::GetParseError_En(result.Code()));
        break;
    }
}

} // namespace nails_io
} // namespace loomora
