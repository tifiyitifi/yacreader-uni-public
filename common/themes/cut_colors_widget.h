#ifndef CUT_COLORS_WIDGET_H
#define CUT_COLORS_WIDGET_H

#include <QColor>
#include <QWidget>

#include <functional>

class AppearanceConfiguration;
class QGridLayout;
class QLineEdit;
class QToolButton;

// The two colours of the reader's cut marks, as one small editor: a swatch that
// opens a colour picker, the same colour as a hex field, and a reset to the
// built-in colour. It writes straight into AppearanceConfiguration, so the page
// editor follows every change without an OK button.
//
// The same widget is used by the reader's options and by the small window the
// cut rail's gear menu opens; the library's options do not show it, because the
// library has no cut mode.
class CutColorsWidget : public QWidget
{
    Q_OBJECT
public:
    explicit CutColorsWidget(AppearanceConfiguration *config, QWidget *parent = nullptr);

private:
    // One row: the label, the swatch, the hex field and the reset button, plus
    // the two calls that name its colour in the configuration.
    struct Row {
        QToolButton *swatch = nullptr;
        QLineEdit *hex = nullptr;
        QToolButton *reset = nullptr;
        std::function<QColor()> read;
        std::function<void(const QColor &)> write;
        QColor defaultColor;
    };

    void buildRow(QGridLayout *layout, int index, Row &row, const QString &label,
                  const QString &objectName, const QColor &defaultColor,
                  std::function<QColor()> read, std::function<void(const QColor &)> write);
    void refreshRow(Row &row);
    void refreshAll();
    // Reads the hex field and writes it to the configuration. An invalid value
    // is not stored and the field says so until the next valid one.
    void commitHex(Row &row);
    void pickColor(Row &row);

    Row inOut;
    Row removal;
    AppearanceConfiguration *config = nullptr;
};

#endif // CUT_COLORS_WIDGET_H
