#ifndef YACREADER_PAGE_EDIT_CUT_COLORS_H
#define YACREADER_PAGE_EDIT_CUT_COLORS_H

#include "appearance_configuration.h"
#include "theme_manager.h"

#include <QColor>
#include <QObject>

namespace YACReader {
namespace PageEdit {

// The two colours of the cut marks, as the settings hold them. They are not part
// of a theme, so switching themes never resets them.
struct CutColors {
    QColor inOut = AppearanceConfiguration::defaultCutInOutColor();
    QColor removal = AppearanceConfiguration::defaultCutRemovalColor();
};

// Ink that stays readable on `background`: near black on a light mark, white on
// a dark one. The marks can be coloured by the reader, so a fixed white would
// vanish on a pale choice.
inline QColor cutContrastColor(const QColor &background)
{
    const qreal luma = 0.299 * background.redF() + 0.587 * background.greenF() + 0.114 * background.blueF();
    return luma > 0.6 ? QColor(20, 20, 20) : QColor(255, 255, 255);
}

// The same shape as Themable, for the two colours: the owner calls
// `initCutColors(this)` once, implements `applyCutColors()`, and both the first
// read and every later change arrive there.
class CutColorable
{
protected:
    void initCutColors(QObject *owner)
    {
        AppearanceConfiguration *config = ThemeManager::instance().getAppearanceConfiguration();
        if (config == nullptr) {
            return;
        }
        QObject::connect(config, &AppearanceConfiguration::cutColorsChanged, owner, [this, config] {
            applyCutColors(CutColors { config->cutInOutColor(), config->cutRemovalColor() });
        });
        applyCutColors(CutColors { config->cutInOutColor(), config->cutRemovalColor() });
    }

    virtual void applyCutColors(const CutColors &colors) = 0;
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_CUT_COLORS_H
