
#ifndef SEARCHQUERY_H
#define SEARCHQUERY_H

#include <QSqlDatabase>

// The number of comics a search returns at most, per library.
constexpr int SearchComicsLimit = 500; // TODO, load this value from settings

QSqlQuery foldersSearchQuery(QSqlDatabase &db, const QString &filter);
// the first 500 comics that match; throws when the filter cannot be parsed
QSqlQuery comicsSearchQuery(QSqlDatabase &db, const QString &filter);
// the first 500 comics of the folder that match; throws when the filter cannot be parsed
QSqlQuery comicsSearchQuery(QSqlDatabase &db, const QString &filter, qulonglong folderId);
// every comic that matches, for a smart list; throws when the filter cannot be parsed
QSqlQuery allComicsSearchQuery(QSqlDatabase &db, const QString &filter);

#endif // SEARCHQUERY_H
