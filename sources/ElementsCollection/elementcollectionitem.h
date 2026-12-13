/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef ELEMENTCOLLECTIONITEM2_H
#define ELEMENTCOLLECTIONITEM2_H

#include <QHash>
#include <QStandardItem>

namespace pugi { class xml_node; }

/**
	@brief The ElementCollectionItem class
	This class represent a item (a directory or an element) in a element collection.
	This class must be herited for specialisation.
	This item is used by ElementsCollectionModel for manage the elements collection
*/
class ElementCollectionItem : public QStandardItem
{
	public:
		ElementCollectionItem();

		enum {Type = UserType+1};
		int type() const override { return Type; }
			/// What an element's item holds besides its name: the words
			/// searched in and its kind (link_type: "terminal",
			/// "master"...). Set by setUpData().
		static constexpr int SearchRole = Qt::UserRole + 1;
		static constexpr int LinkTypeRole = Qt::UserRole + 2;

		virtual bool isDir() const = 0;
		virtual bool isElement() const = 0;
		virtual QString localName() = 0;
		virtual QString name() const = 0;
		virtual QString collectionPath() const = 0;
		virtual bool isCollectionRoot() const = 0;
		virtual void addChildAtPath(const QString &collection_name) = 0;
		virtual void setUpData() = 0;
		virtual void setUpIcon() = 0;
		virtual void clearData();

		ElementCollectionItem *lastItemForPath(const QString &path, QString &no_found_path);
		ElementCollectionItem *childWithCollectionName(const QString& name) const;
		QList<QStandardItem *> directChilds() const;
		int rowForInsertItem(const QString &name);
		ElementCollectionItem *itemAtPath(const QString &path);

		QList<ElementCollectionItem *> elementsDirectChild() const;
		QList<ElementCollectionItem *> directoriesDirectChild() const;
		QList<ElementCollectionItem *> elementsChild() const;
		QList<ElementCollectionItem *> directoriesChild() const;
		QList<ElementCollectionItem *> items() const;

		QVariant data(int role = Qt::UserRole + 1) const override;
		void setData(const QVariant &value, int role = Qt::UserRole + 1) override;
		void applyDeferredData();

	protected:
		void setKindData(const pugi::xml_node &definition);

	private:
			/// Values set by setUpData() while it runs on a worker thread,
			/// see setData(). Only ever touched by that one worker thread,
			/// until applyDeferredData() empties it on the GUI thread.
		QHash<int, QVariant> m_deferred_data;
};

void setUpData(ElementCollectionItem *eci);

#endif // ELEMENTCOLLECTIONITEM2_H
