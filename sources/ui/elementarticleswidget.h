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
#ifndef ELEMENTARTICLESWIDGET_H
#define ELEMENTARTICLESWIDGET_H

#include "abstractelementpropertieseditorwidget.h"
#include <diagramcontext.h>
#include <materiallist/materiallist.h>

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <array>

class DeviceType;
class Element;
class ElementInfoPartWidget;
class QLabel;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QUndoCommand;
struct MaterialRecord;

/**
	@brief The ElementArticlesWidget class
	Provides a master-detail editor tab for the five native article slots
	of an element (main article + four auxiliary articles).
*/
class ElementArticlesWidget : public AbstractElementPropertiesEditorWidget
{
	Q_OBJECT

	public:
		static constexpr int kBlockCount = 5;

		explicit ElementArticlesWidget(Element *elmt, QWidget *parent = nullptr);
		explicit ElementArticlesWidget(const QList<Element *> &elements, QWidget *parent = nullptr);
		~ElementArticlesWidget() override;

		static QStringList managedKeys();

		void setElement(Element *element) override;
		void setElements(const QList<Element *> &elements);
		bool isMultiEdit() const { return m_elements.size() > 1; }
		void applyMultiChanges(QHash<Element *, DiagramContext> &contexts) const;
		void apply() override;
		void reset() override;
		QUndoCommand *associatedUndo() const override;
		QString title() const override { return tr("Parts"); }
		bool setLiveEdit(bool live_edit) override;
		void updateUi() override;
		DiagramContext currentInfo() const;
		QSize sizeHint() const override;
		QSize minimumSizeHint() const override;

	protected:
		void enableLiveEdit() override;
		void disableLiveEdit() override;

	private slots:
		void elementInfoChange();
		void addArticle();
		void removeCurrentArticle();
		void currentArticleChanged(int row);
		void articleItemChanged(QTreeWidgetItem *item, int column);

	private:
		void buildInterface();
		QWidget *buildBlockPage(int block);
		void refreshArticleList(int preferred_block = -1);
		void updateArticleListRow(int block);
		void updateActionButtons();
		bool blockHasData(int block) const;
		QString articleSubtitle(int block) const;
		QString articleQuantity(int block) const;
		void materialFromFile(int block);
		void applyMaterialRecord(const MaterialRecord &record, int block);
		void autoFillFromArticleNumber(int block, const QString &article_number);
		void refreshMaterialCache() const;
		bool findMaterialByArticleNumber(const QString &article_number,
										 MaterialRecord *out) const;
		void mergeMaterialListSuggestions();
		ElementInfoPartWidget *partForKey(const QString &key) const;
		void updateTypeRow();
		void bringTypeNow();
		void chooseTypeSymbol();
		void changeType();
		DeviceType typeToBring(const DiagramContext &info) const;
		QStringList libraryTypes() const;
		int currentBlock() const;
		bool isHostedInDock() const;

	private:
		QSplitter *m_splitter = nullptr;
		QWidget *m_left_panel = nullptr;
		QWidget *m_right_panel = nullptr;
		QTreeWidget *m_article_list = nullptr;
		QPushButton *m_add_btn = nullptr;
		QPushButton *m_remove_btn = nullptr;
		QLabel *m_page_header_label = nullptr;
		QPushButton *m_pick_material_btn = nullptr;
		QStackedWidget *m_stack = nullptr;
		QList<ElementInfoPartWidget *> m_parts;
		std::array<QList<ElementInfoPartWidget *>, kBlockCount> m_block_parts{};
		std::array<QWidget *, kBlockCount> m_block_pages{};
		std::array<bool, kBlockCount> m_explicitly_added{};
		std::array<bool, kBlockCount> m_designation_edited{};
		bool m_applying_material = false;
		mutable QString m_material_cache_path;
		mutable QDateTime m_material_cache_mtime;
		mutable qint64 m_material_cache_size = -1;
		mutable MaterialListData m_material_cache;
			///The article numbers and categories of m_material_cache, sorted
			///and without duplicates, and the same case folded for lookups
		mutable QStringList m_material_designations;
		mutable QSet<QString> m_material_designations_folded;
		mutable QStringList m_material_categories;
		mutable QSet<QString> m_material_categories_folded;
		QMap<QString, QString> m_loaded_values;
		QMap<QString, QString> m_pending_extra_info;
		bool m_ui_built = false;
		QLabel *m_type_label = nullptr;	///< the device type the model names
		QPushButton *m_type_symbol_button = nullptr;
		QPushButton *m_type_change_button = nullptr;
		mutable QStringList m_library_types;	///< the user's, read once
		mutable bool m_library_read = false;
			///Live, the type is brought when the model's edit is finished
			///or a part is picked: not for each letter typed
		bool m_bring_type = false;
		QList<QPointer<Element>> m_elements;
		QHash<QString, QString> m_multi_initial_values;
		QSet<QString> m_multi_mixed_keys;
		QSet<QString> m_multi_edited_keys;
		bool m_multi_updating = false;

		friend class tst_elementarticleswidget;
};

#endif // ELEMENTARTICLESWIDGET_H
