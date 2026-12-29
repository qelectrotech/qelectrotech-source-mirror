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
#ifndef TITLEBLOCKPROPERTIESWIDGET_H
#define TITLEBLOCKPROPERTIESWIDGET_H

#include <autoNum/numerotationcontext.h>
#include <qet.h>
#include <qetproject.h>
#include <titleblockproperties.h>
#include "diagramcontextwidget.h"

#include <QSet>
#include <QWidget>

class NumerotationContext;
class QETProject;
class QMenu;
class TitleBlockTemplatesCollection;
class TitleBlockTemplate;

namespace Ui {
	class TitleBlockPropertiesWidget;
}

class TitleBlockPropertiesWidget : public QWidget
{
		Q_OBJECT

	public:
		explicit TitleBlockPropertiesWidget(
			const TitleBlockProperties &titleblock = TitleBlockProperties(),
			bool current_date = false,
			QETProject *project = nullptr,
			QWidget *parent = nullptr);
		explicit TitleBlockPropertiesWidget(
			TitleBlockTemplatesCollection *tbt_collection,
			const TitleBlockProperties &titleblock = TitleBlockProperties(),
			bool current_date = false,
			QETProject *project = nullptr,
			QWidget *parent = nullptr);
		explicit TitleBlockPropertiesWidget(
			QList <TitleBlockTemplatesCollection *> tbt_collection,
			const TitleBlockProperties &titleblock = TitleBlockProperties(),
			bool current_date = false,
			QETProject *project = nullptr,
			QWidget *parent = nullptr);
		~TitleBlockPropertiesWidget() override;

		static const QSet<QString> &standardVariables();

		void setProperties(const TitleBlockProperties &properties);
		TitleBlockProperties properties() const;
		TitleBlockProperties propertiesAutoNum(QString autoNum) const;
		TitleBlockTemplateLocation currentTitleBlockLocation () const;
		void setPropertiesWithAutoNum(
				const TitleBlockProperties &properties,
				QString autoNum);

		void setTitleBlockTemplatesVisible(const bool &visible);
		void setReadOnly (const bool &ro);
		int currentTitleBlockHeight() const;
		Qt::Edge currentTitleBlockEdge() const;
		Qt::Alignment currentTitleBlockAlign() const;

		static void addTemplateVariables(
				DiagramContext &context,
				const TitleBlockTemplate *tpl);

	private:
		void addCollection (
				TitleBlockTemplatesCollection *tbt_collection);
		QString currentTitleBlockTemplateName () const;
		void initDialog(const bool &current_date, QETProject *project);
		int getIndexFor (const QString &tbt_name,
				 const QET::QetCollection collection) const;
		TitleBlockTemplate *templateForIndex (int index) const;
		void addTemplateVariables (DiagramContext &context, int index) const;

	private slots:
		void editCurrentTitleBlockTemplate();
		void duplicateCurrentTitleBlockTemplate();
		void updateTemplateList();
		void changeCurrentTitleBlockTemplate(int);
		void on_m_date_now_pb_clicked();
		void on_m_edit_autofolionum_pb_clicked();

	signals:
		void set_auto_page_num() const;
		void openAutoNumFolioEditor (QString);
		void titleBlockSizeChanged(int height, Qt::Edge edge, Qt::Alignment align);

	private:
		Ui::TitleBlockPropertiesWidget *ui;
		DiagramContextWidget *m_dcw;
			/// keys of the context given to setProperties()
		QStringList m_context_keys;
		QAction *m_tbt_edit, *m_tbt_duplicate;
		QMenu *m_tbt_menu;
		QList <TitleBlockTemplatesCollection *> m_tbt_collection_list;
		QList <QET::QetCollection> m_map_index_to_collection_type;
		QList <QString> keys_2;
			/// auto_page_num as given to setProperties(), returned
			/// unchanged unless the user picks another folio numbering
		QString m_auto_page_num;
		bool m_auto_page_num_picked = false;
};

#endif // TITLEBLOCKPROPERTIESWIDGET_H
