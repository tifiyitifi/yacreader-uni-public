#ifndef YACREADER_PAGE_EDIT_PREVIEW_CUT_PANEL_H
#define YACREADER_PAGE_EDIT_PREVIEW_CUT_PANEL_H

#include "page_edit/page_edit_plan.h"
#include "panels/floating_panel.h"
#include "themable.h"

#include <QColor>
#include <QWidget>

class QLabel;
class QRadioButton;
class QPushButton;
class QWheelEvent;

namespace YACReader {
namespace PageEdit {

// The preview's control panel, floating over the page while the preview is on.
// It is always open and opaque: the reader can change the rule, save or turn the
// preview off without first finding it with the mouse. Its title bar and its
// empty areas drag it; the place is a share of the page area, so it survives
// a resize, and the radio buttons and the save button keep their clicks.
//
// The panel is a sheet over the page, so it cannot use the application palette:
// its colours come from the theme, like the rest of the cut panels, and the
// content is painted on them. It shares the floating base with the tool window
// and the capture workspace but stays a window of its own: the cross-page block
// and the preview answer different questions and may be on screen together
// (panels X34).
class PreviewCutPanel : public YACReader::Panels::FloatingPanel, protected Themable
{
    Q_OBJECT
public:
    explicit PreviewCutPanel(QWidget *parent = nullptr);

    void setRule(CutRule rule);
    void setCounts(int kept, int total);
    void setKeyText(const QString &key);

signals:
    void ruleChanged(YACReader::PageEdit::CutRule rule);
    void saveRequested(YACReader::PageEdit::CutRule rule);
    void disableRequested();

protected:
    void applyTheme(const Theme &theme) override;
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    // A wheel over the panel still scrolls the page instead of stopping at a
    // widget that happens to cover it.
    void wheelEvent(QWheelEvent *event) override;
    QPoint defaultPosition() const override;

private:
    // The old reader stored the panel's centre as `previewCutPanelX/Y`; the
    // shared store keeps the top-left as a share of the page area. One opening
    // reads the old pair and writes the new shape.
    bool adoptLegacyPosition();
    void restorePlaceOnce();

    QWidget *content = nullptr;
    QLabel *titleLabel = nullptr;
    QLabel *keyLabel = nullptr;
    QLabel *countsLabel = nullptr;
    QRadioButton *keepRangesButton = nullptr;
    QRadioButton *combinedButton = nullptr;
    QRadioButton *removeOnlyButton = nullptr;
    QPushButton *saveButton = nullptr;
    CutRule rule = CutRule::KeepRangesMinusRemoved;
    bool placeRestored = false;
    // the colours of the theme, applied when the theme changes
    QColor backdrop { 0, 0, 0 };
    QColor foreground { 235, 235, 235 };
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PREVIEW_CUT_PANEL_H
