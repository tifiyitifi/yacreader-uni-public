#include "yacreader_comic_info_helper.h"

#include "comic_model.h"

YACReaderComicInfoHelper::YACReaderComicInfoHelper(QObject *parent)
    : QObject(parent), model(nullptr)
{
}

void YACReaderComicInfoHelper::setModel(ComicModel *model)
{
    this->model = model;
}

// Every edit goes through `supports()`: a row that cannot be edited, like a placeholder or
// a row of a page that does not know which library it belongs to, leaves the model alone.
void YACReaderComicInfoHelper::rate(int index, int rating)
{
    if (model == nullptr)
        return;

    const auto comic = model->index(index, 0);
    if (model->supports(comic, ComicAction::SetReadState))
        model->updateRating(rating, comic);
}

void YACReaderComicInfoHelper::setRead(int index, bool read)
{
    YACReaderComicReadStatus status;
    read ? (status = YACReaderComicReadStatus::Read) : (status = YACReaderComicReadStatus::Unread);

    if (model == nullptr)
        return;

    const auto comic = model->index(index, 0);
    if (model->supports(comic, ComicAction::SetReadState))
        model->setComicsRead(QModelIndexList() << comic, status);
}

void YACReaderComicInfoHelper::addToFavorites(int index)
{
    if (model == nullptr)
        return;

    const auto comic = model->index(index, 0);
    if (model->supports(comic, ComicAction::AddToFavorites))
        model->addComicsToFavorites(QModelIndexList() << comic);
}

void YACReaderComicInfoHelper::removeFromFavorites(int index)
{
    if (model == nullptr)
        return;

    // A comic that can be a favorite can also stop being one; the row is needed either way.
    const auto comic = model->index(index, 0);
    if (model->supports(comic, ComicAction::AddToFavorites))
        model->deleteComicsFromFavorites(QModelIndexList() << comic);
}
