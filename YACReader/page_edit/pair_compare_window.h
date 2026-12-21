#ifndef YACREADER_PAGE_EDIT_PAIR_COMPARE_WINDOW_H
#define YACREADER_PAGE_EDIT_PAIR_COMPARE_WINDOW_H

#include "pair_alignment.h"
#include "pair_verifier.h"
#include "themable.h"

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QWidget>

#include <atomic>
#include <memory>

class QCloseEvent;
class QKeyEvent;
class QLabel;
class QSplitter;
class QThread;
class QPushButton;

template<typename T>
class QFutureWatcher;

namespace YACReader {
namespace PageEdit {

class CutFlowPanel;
class PairPageReader;
class PairPageView;

// The original and the copy a save produced, side by side, each as a vertical
// page rail and the full page, walked as one: the same content on both sides for
// as long as the copy has it, and a placeholder that says how many pages are
// missing where it does not.
//
// The window exists for one thing: checking that a saved copy holds the pages it
// should. It takes two files of the same book and nothing else — no editing, no
// other comic to pick, no library — so it cannot be mistaken for the reader's
// general comparison.
class PairCompareWindow : public QWidget, protected Themable
{
    Q_OBJECT
public:
    explicit PairCompareWindow(QWidget *parent = nullptr);
    ~PairCompareWindow() override;

    // Opens the window on the two files, at the pair that shows `leftPage` of the
    // original. Calling it again replaces what the window compares.
    void compare(const QString &leftPath, const QString &rightPath, int leftPage);
    bool isComparing() const { return !leftFile.isEmpty(); }
    QString leftPath() const { return leftFile; }
    QString rightPath() const { return rightFile; }

signals:
    void closed();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void applyTheme(const Theme &theme) override;

private:
    struct Pane {
        CutFlowPanel *rail = nullptr;
        PairPageView *view = nullptr;
    };

    void buildUi();
    Pane createPane(QSplitter *splitter, int side);
    void resetComparison();
    void onOpened(int token, const QStringList &leftNames, const QStringList &rightNames, const QString &error);
    void onPageReady(int token, int side, int page, const QByteArray &bytes);
    void onPageImageReady(int token, int side, int page, const QImage &image);
    void onPageFailed(int token, int side, int page);
    void goToStep(int step);
    void stepBy(int delta);
    void updateViews();
    void updateStepLabel();
    void updateBanner();
    void updateVerdict();
    void startVerification(const QVector<PairVerifyEntry> &pairs);
    void applyVerification(const PairVerifyResult &result);
    void cancelVerification();
    void pump();
    void shutdown();
    void requestThumbnail(int side, int page);

    CutFlowPanel *railOf(int side) const { return panes[side].rail; }
    PairPageView *viewOf(int side) const { return panes[side].view; }

    Pane panes[2];
    QLabel *banner = nullptr;
    QLabel *stepLabel = nullptr;
    QLabel *verdictLabel = nullptr;
    QLabel *verifySummary = nullptr;
    QPushButton *firstDifferentButton = nullptr;
    QPushButton *firstMissingButton = nullptr;
    QSplitter *splitter = nullptr;
    QThread *thread = nullptr;
    PairPageReader *reader = nullptr;

    QString leftFile;
    QString rightFile;
    int startPage = 0;
    // Every request and answer carries it, so a page of a comparison that has been
    // replaced is never shown as one of the current one.
    int token = 0;
    PairAlignment alignment;
    int step = -1;
    // The summary of the whole comparison: how many pairs match, how many differ
    // and how many pages the copy lacks, plus the two steps the buttons jump to.
    int missingPages = 0;
    int extraPages = 0;
    int firstMissingStep = -1;
    int firstDifferentStep = -1;
    QFutureWatcher<PairVerifyResult> *verifyWatcher = nullptr;
    std::shared_ptr<std::atomic_bool> verifyCancelled;
    // The page each side should show, the page that is being read, and the page
    // that is on screen.
    int desired[2] = { -1, -1 };
    int requested[2] = { -1, -1 };
    int shown[2] = { -1, -1 };
    QImage pageImage[2];
    QByteArray pageBytes[2];
};

} // namespace PageEdit
} // namespace YACReader

#endif // YACREADER_PAGE_EDIT_PAIR_COMPARE_WINDOW_H
