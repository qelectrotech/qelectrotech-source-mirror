/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPSYMBOLS_H
#define MCPSYMBOLS_H

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

/**
	@brief Finds symbols in an element collection, by name in any language.

	Reading a collection takes a moment, so what was read is kept until a
	symbol is added, removed or changed.
*/
class McpSymbols
{
	public:
		/// @p collections: folder of each element collection, by scheme
		QJsonObject search(const QJsonObject &arguments,
				const QMap<QString, QString> &collections,
				const std::function<bool(const QString &)> &leads_out);

	private:
		struct Symbol {
				QString path; ///< in its folder
				QString name, link_type, kind;
				QStringList languages, terminals;
				bool ambiguous = false;
				QJsonValue width, height;
				QSet<QString> words;
		};
		struct Folder {
				bool read = false;
				QStringList state; ///< of each file when it was read
				QList<Symbol> symbols;
		};
		const Folder &folder(const QString &path,
				const std::function<bool(const QString &)> &skipped);

		QHash<QString, Folder> m_folders;
};

#endif // MCPSYMBOLS_H
