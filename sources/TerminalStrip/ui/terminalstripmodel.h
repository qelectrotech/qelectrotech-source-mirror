/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef TERMINALSTRIPMODEL_H
#define TERMINALSTRIPMODEL_H

#include <QAbstractTableModel>
#include <QObject>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QHash>
#include <QColor>

#include <TerminalStrip/terminalstrip.h>
#include "modelTerminalData.h"
#include <utils/qetsettings.h>

//Code to use QColor as key for QHash
inline size_t qHash(const QColor &key, size_t seed = 0) {
	return qHash(key.rgba(), seed);
}

//needed to use QPointer<Element> as key of QHash
inline uint qHash(const QPointer<Element> &key, uint seed) {
	if (key)
		return qHash(key->uuid(), seed);
	else
		return qHash(QUuid(), seed);
}

class TerminalStrip;

class TerminalStripModel : public QAbstractTableModel
{
	public:
		enum Column {
			Pos = 0,
			Level = 1,
			Level0 = 2,
			Level1 = 3,
			Level2 = 4,
			Level3 = 5,
			Label = 6,
			Conductor = 7,
			XRef = 8,
			Cable = 9,
			CableWire = 10,
			CableTarget = 11,
			Type = 12,
			Function = 13,
			Form = 14,
			Led = 15,
			Shield = 16,
			Color = 17,
			Section = 18,
			Width = 19,
			Separator = 20,
			EndStop = 21,
			ClampingPoints = 22,
				///Last, only there with
				///QetSettings::stripTerminalsGivenPart()
			PartNumber = 23,
			Invalid = 99
		};

		static int levelForColumn(TerminalStripModel::Column column);
		static TerminalStripModel::Column columnTypeForIndex(const QModelIndex &index);

			///Role of the Width column : the label of the terminal chosen in the catalog.
			///setData() with this role takes a QVariantMap {"mm": width, "entry": label}
		static constexpr int CatalogEntryRole = Qt::UserRole + 1;
		///The UUID of the cable supplying this terminal's shield.
		static constexpr int ShieldCableRole = Qt::UserRole + 2;

		Q_OBJECT
	public:
		TerminalStripModel(TerminalStrip *terminal_strip, QObject *parent = nullptr);
		void setTerminalStrip(TerminalStrip *terminal_strip);
		QVector<::Cable *> projectCables() const;

		virtual int rowCount    (const QModelIndex &parent = QModelIndex()) const override;
		virtual int columnCount (const QModelIndex &parent = QModelIndex()) const override;
		virtual QVariant data   (const QModelIndex &index, int role = Qt::DisplayRole) const override;
		virtual bool setData (const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
		virtual QVariant headerData (int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
		virtual Qt::ItemFlags flags (const QModelIndex &index) const override;
		QVector<modelRealTerminalData> modifiedmodelRealTerminalData() const;
		void reloadPartNumbers();

		QVector<modelPhysicalTerminalData> modelPhysicalTerminalDataForIndex(QModelIndexList index_list) const;
		QVector<modelRealTerminalData> modelRealTerminalDataForIndex(QModelIndexList index_list) const;
		modelRealTerminalData modelRealTerminalDataForIndex(const QModelIndex &index) const;

		void buildBridgePixmap(const QSize &pixmap_size);

		void reload();

	private:
		void fillPhysicalTerminalData();
		void followXrefLabel();
		modelRealTerminalData dataAtRow(int row) const;
		void replaceDataAtRow(modelRealTerminalData data, int row);
		modelPhysicalTerminalData physicalDataAtIndex(int index) const;
		modelRealTerminalData realDataAtIndex(int index) const;
		QPixmap bridgePixmapFor(const QModelIndex &index) const;

	private:
			//Where the data of one row of the table sit in m_physical_data.
			//The view asks for every cell of every row, over and over (paint,
			//flags, row height), so looking a row up must be a lookup and not
			//a walk through the whole strip each time.
		struct RowPlace
		{
			int physical_;	//index in m_physical_data
			int real_;		//index in the real_data of that physical terminal
		};

		QPointer<TerminalStrip> m_terminal_strip;
			//To the terminal plan settings of the project of the strip
		QMetaObject::Connection m_layout_connection;
			//Modified cells of each real terminal (spare terminals have no element)
		QHash<const RealTerminal *, QVector<bool>> m_modified_cell;
		QVector<modelPhysicalTerminalData> m_physical_data;
		const bool m_part_column = QetSettings::stripTerminalsGivenPart();
			//One RowPlace by row, filled with m_physical_data (see fillPhysicalTerminalData)
		QVector<RowPlace> m_row_index;
			//Number of rows held in m_row_index, so rowCount() needs no walk
		int m_row_count = 0;
		struct BridgePixmap
		{
				QPixmap top_,
						middle_,
						bottom_,
						none_;
		};

		BridgePixmap pixmapsForColor(const QColor &color) const;
		QSize m_bridge_pixmap_size;
		mutable QHash<QColor, BridgePixmap> m_bridges_pixmaps;

};

class TerminalStripModelDelegate : public QStyledItemDelegate
{
	Q_OBJECT

	public:
		TerminalStripModelDelegate(QObject *parent = Q_NULLPTR);

		QWidget *createEditor(
				QWidget *parent,
				const QStyleOptionViewItem &option,
				const QModelIndex &index) const override;
		void setEditorData(
				QWidget *editor,
				const QModelIndex &index) const override;
		void setModelData(
				QWidget *editor,
				QAbstractItemModel *model,
				const QModelIndex &index) const override;
		bool eventFilter(QObject *object, QEvent *event) override;

		void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

		void setManufacturer(const QString &manufacturer);

	private:
			///Manufacturer of the terminals proposed in the Width column, empty = all
		QString m_manufacturer;
};

#endif // TERMINALSTRIPMODEL_H
