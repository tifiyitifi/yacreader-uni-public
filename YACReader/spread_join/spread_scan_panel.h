#ifndef SPREAD_SCAN_PANEL_H
#define SPREAD_SCAN_PANEL_H

#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;

// The cross-page tools of "join page manga spreads", as the block of the pane's
// tool window. It carries the scan progress, the sensitivity and the two manual
// corrections; the window owns the frame, the title, the close, the place and
// the fading, so the block has none of its own (panels X33).
//
// It is not a floating panel in the sense of `Panels::FloatingPanel`: it never
// appears alone. A page manga shows it inside the window the scan brought up,
// and the reader closes the window, not the block.
class SpreadScanPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SpreadScanPanel(QWidget *parent = nullptr);

    void setProgress(const QString &text, int percent);
    // The scan is over: the progress row folds away and the corrections stay.
    void completeProgress();

    // The sensitivity the panel shows: 0 strict, 1 balanced, 2 loose. Setting it
    // does not emit sensitivityChanged().
    void setSensitivity(int level);
    int sensitivity() const;
    // Both automatic switches are on the block whatever the reading mode on
    // screen is. Setting them does not emit the changed signals. They stay
    // usable even when the join is off: they are the way back on. The cut mode
    // turns joining off for the view, so the switches are locked there.
    void setAutoJoinPaged(bool enabled);
    void setAutoJoinContinuous(bool enabled);
    void setAutoJoinSwitchesEnabled(bool enabled);
    // What the pair on screen is judged as: automatic, manually joined, or
    // manually split.
    void setPairStatus(const QString &text);
    // Highlights the direction the pair is shown in. `joined` false clears both
    // buttons: the pair is not a spread (yet).
    void setPairSide(bool currentOnLeft, bool joined);
    // Enables the correction buttons; off while no pair can be edited.
    void setActionsEnabled(bool enabled);

signals:
    // The percentage on the note changed. Used by the tests to follow the scan
    // without depending on how long the note stays on screen.
    void progressChanged(int percent);
    // The sensitivity combo changed; the viewer stores it and rescans.
    void sensitivityChanged(int level);
    // The reader turned the paged automatic join on or off; the viewer stores
    // it, rescans and tells the menu and the options.
    void autoJoinPagedChanged(bool enabled);
    // The reader turned the continuous automatic join on or off; the viewer
    // stores it, rescans and tells the options.
    void autoJoinContinuousChanged(bool enabled);
    // The reader marked the pair on screen as not a spread. Again undoes it.
    void notSpreadRequested();
    // The reader joined the pair with the next page by hand, choosing where the
    // page on screen goes. `currentPageOnLeft` is what the button says.
    void joinSideRequested(bool currentPageOnLeft);
    // The reader asked for the open comic's automatic scan to be measured
    // again. The manual verdicts are not touched.
    void rescanRequested();
    // The reader dropped every manual verdict of the open comic.
    void clearRequested();

private:
    QLabel *progressLabel = nullptr;
    QProgressBar *progressBar = nullptr;
    QLabel *pairLabel = nullptr;
    QCheckBox *autoJoinCheckBox = nullptr;
    QCheckBox *autoJoinContinuousCheckBox = nullptr;
    QComboBox *sensitivityCombo = nullptr;
    QPushButton *notSpreadButton = nullptr;
    QPushButton *leftButton = nullptr;
    QPushButton *rightButton = nullptr;
    QPushButton *rescanButton = nullptr;
    QPushButton *clearButton = nullptr;
    int percent = 0;
    bool autoJoinSwitchesEnabled = true;
};

#endif
