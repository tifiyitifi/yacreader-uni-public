#ifndef YACREADER_COMPARE_TOOLS_PANEL_H
#define YACREADER_COMPARE_TOOLS_PANEL_H

#include "compare_session.h"

#include <QVector>
#include <QWidget>

class QAction;
class QCheckBox;
class QGridLayout;
class QLabel;
class QToolButton;

namespace YACReader {
namespace Compare {

// The tools of the comparison view: the page of each pane and the four tools of the
// comparison, in two rows.
//
// It is the top of the side panel, not an overlay over the panes: the panel is the column of the
// window, so the tools cannot cover the artwork and cannot be dragged away from it. One grid
// holds the whole top: the page of each pane on its first row, the four tiles under it, each
// with the name of the tool and, under it, the key bound to it. The two columns share the width
// of the panel and the labels sit over the tiles they describe. The tiles are a 2 x 2 grid:
// `Link` and `Swap` over the two keys of the comparison, so they keep the shape of a hand's
// keys and line up with the actions and the marks below them.
//
// The actions are created by the window, because they also have shortcuts and appear in the
// menus; this panel only lays them out and keeps the page labels in step, so the strip, the
// keys, the link icons and the menus cannot drift apart.
class CompareToolsPanel : public QWidget
{
    Q_OBJECT
public:
    // How the two compare keys divide their work, in the words of the tiles. The keys and the
    // actions are the window's; this only names the two tiles that mirror them.
    enum class KeyLayout {
        ToggleAndSwitch,
        SwitchAndExit
    };

    CompareToolsPanel(QAction *linkAction, QAction *swapAction, QAction *switchAction,
                      QAction *exitAction, QWidget *parent = nullptr);

    void setState(int leftPage, int leftCount, int rightPage, int rightCount);
    // The pane that is receiving the keys is shown in bold, like its bulb is lit.
    void setActiveSide(Side side);
    // Reads the shortcuts again: they belong to the user and can be rebound while the
    // comparison is open.
    void refreshShortcuts();
    // Names the last two tiles after the layout in force: with the toggle layout the third
    // tile closes the comparison and the fourth switches the pane; with the original one the
    // third enters or switches and the fourth closes.
    void setKeyLayout(KeyLayout layout);
    // Whether deleting a comic ends the comparison on the comic that is left. The window
    // owns the behaviour and its stored value; this only mirrors it.
    void setLeaveOnDelete(bool enabled);
    bool leaveOnDelete() const;

signals:
    // The user chose whether a deletion leaves the comparison.
    void leaveOnDeleteChanged(bool enabled);

private:
    // One tool of the strip: the action it mirrors, the tile that holds it, and the two lines
    // inside it (the name that says what it does, the key that runs it). An action with no
    // shortcut shows `glyph` instead, so a tool that lives only here still has a face.
    struct ToolButton {
        QAction *action = nullptr;
        QToolButton *button = nullptr;
        QLabel *keyLabel = nullptr;
        QLabel *nameLabel = nullptr;
        QString keyGlyph;
    };

    void addToolButton(QAction *action, const QString &name, const QString &objectName,
                       const QString &keyGlyph = QString());
    void updateShortcutHints();
    // The face of a tile: the key that runs it, or the glyph of a tool that only lives here.
    QString keyText(const ToolButton &tool) const;
    // The two lines take their colour from the palette roles of the tile, so the theme switch
    // reaches them and a pressed tile turns its text around with its background.
    void updateTileColors();
    void updateLabels();

    QLabel *leftLabel = nullptr;
    QLabel *rightLabel = nullptr;
    QGridLayout *toolsGrid = nullptr;
    QCheckBox *leaveOnDeleteBox = nullptr;
    QVector<ToolButton> toolButtons;
    int leftPage = 0;
    int leftCount = 0;
    int rightPage = 0;
    int rightCount = 0;
    Side activeSide = Side::Left;
};

}
}

#endif // YACREADER_COMPARE_TOOLS_PANEL_H
