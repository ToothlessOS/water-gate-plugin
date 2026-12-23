#include "localization.h"

namespace watergate {

const char* text(UiText key, UiLanguage language) {
    switch (key) {
#define WATERGATE_TEXT_CASES(id, zh, en) \
    case UiText::id:                      \
        return language == UiLanguage::Chinese ? zh : en;
        WATERGATE_TEXT_TABLE(WATERGATE_TEXT_CASES)
#undef WATERGATE_TEXT_CASES
        case UiText::Count:
        default:
            return "";
    }
}

}  // namespace watergate

#undef WATERGATE_TEXT_TABLE
