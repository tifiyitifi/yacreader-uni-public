#include "panel_layout_store.h"

#include "configuration.h"

#include <QSettings>

namespace YACReader {
namespace Panels {

namespace {

const QString kRoot = QStringLiteral("panels/v1");

QString positionKey(const QString &id, const char *part)
{
    return kRoot + QStringLiteral("/position/") + id + QLatin1Char('/') + QLatin1String(part);
}

QString sizeKey(const QString &id)
{
    return kRoot + QStringLiteral("/size/") + id;
}

QString sectionKey(const QString &id, const char *part)
{
    return kRoot + QStringLiteral("/sections/") + id + QLatin1Char('/') + QLatin1String(part);
}

QString hostKey(const QString &id, const char *part)
{
    return kRoot + QStringLiteral("/hosts/") + id + QLatin1Char('/') + QLatin1String(part);
}

} // namespace

PanelLayoutStore &PanelLayoutStore::shared()
{
    static PanelLayoutStore store;
    return store;
}

PanelLayoutStore::PanelLayoutStore(QSettings *settings)
    : explicitSettings(settings), followConfiguration(settings == nullptr)
{
}

QSettings *PanelLayoutStore::settings() const
{
    if (followConfiguration) {
        return Configuration::getConfiguration().getSettings();
    }
    return explicitSettings;
}

bool PanelLayoutStore::hasPosition(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return false;
    }
    return settings()->contains(positionKey(id, "fraction")) || settings()->contains(positionKey(id, "point"));
}

QPointF PanelLayoutStore::positionFraction(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return QPointF(-1, -1);
    }
    return settings()->value(positionKey(id, "fraction"), QPointF(-1, -1)).toPointF();
}

QPoint PanelLayoutStore::positionPoint(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return QPoint(-1, -1);
    }
    return settings()->value(positionKey(id, "point"), QPoint(-1, -1)).toPoint();
}

void PanelLayoutStore::setPositionFraction(const QString &id, const QPointF &fraction)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->setValue(positionKey(id, "fraction"), fraction);
    settings()->remove(positionKey(id, "point"));
}

void PanelLayoutStore::setPositionPoint(const QString &id, const QPoint &point)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->setValue(positionKey(id, "point"), point);
    settings()->remove(positionKey(id, "fraction"));
}

void PanelLayoutStore::clearPosition(const QString &id)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->remove(positionKey(id, "fraction"));
    settings()->remove(positionKey(id, "point"));
}

bool PanelLayoutStore::hasSize(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return false;
    }
    return settings()->contains(sizeKey(id));
}

QSize PanelLayoutStore::size(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return QSize();
    }
    return settings()->value(sizeKey(id), QSize()).toSize();
}

void PanelLayoutStore::setSize(const QString &id, const QSize &size)
{
    if (settings() == nullptr || id.isEmpty() || !size.isValid()) {
        return;
    }
    settings()->setValue(sizeKey(id), size);
}

void PanelLayoutStore::clearSize(const QString &id)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->remove(sizeKey(id));
}

bool PanelLayoutStore::sectionCollapsed(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return false;
    }
    return settings()->value(sectionKey(id, "collapsed"), false).toBool();
}

void PanelLayoutStore::setSectionCollapsed(const QString &id, bool collapsed)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    if (collapsed) {
        settings()->setValue(sectionKey(id, "collapsed"), true);
    } else {
        settings()->remove(sectionKey(id, "collapsed"));
    }
}

QString PanelLayoutStore::sectionHome(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return QString();
    }
    return settings()->value(sectionKey(id, "home")).toString();
}

void PanelLayoutStore::setSectionHome(const QString &id, const QString &hostId)
{
    if (settings() == nullptr || id.isEmpty() || hostId.isEmpty()) {
        return;
    }
    settings()->setValue(sectionKey(id, "home"), hostId);
}

bool PanelLayoutStore::sectionDetached(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return false;
    }
    return settings()->value(sectionKey(id, "detached"), false).toBool();
}

void PanelLayoutStore::setSectionDetached(const QString &id, bool detached)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    if (detached) {
        settings()->setValue(sectionKey(id, "detached"), true);
    } else {
        settings()->remove(sectionKey(id, "detached"));
    }
}

QStringList PanelLayoutStore::hostSections(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return QStringList();
    }
    return settings()->value(hostKey(id, "sections"), QStringList()).toStringList();
}

void PanelLayoutStore::setHostSections(const QString &id, const QStringList &sections)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->setValue(hostKey(id, "sections"), sections);
}

bool PanelLayoutStore::hostVisible(const QString &id) const
{
    if (settings() == nullptr || id.isEmpty()) {
        return true;
    }
    return settings()->value(hostKey(id, "visible"), true).toBool();
}

void PanelLayoutStore::setHostVisible(const QString &id, bool visible)
{
    if (settings() == nullptr || id.isEmpty()) {
        return;
    }
    settings()->setValue(hostKey(id, "visible"), visible);
}

void PanelLayoutStore::reset()
{
    if (settings() == nullptr) {
        return;
    }
    settings()->remove(kRoot);
}

} // namespace Panels
} // namespace YACReader
