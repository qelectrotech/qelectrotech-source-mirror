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
#ifndef SELECTIONPROPERTIESDOCKWIDGET_H
#define SELECTIONPROPERTIESDOCKWIDGET_H

#include <QDockWidget>
#include <QPointer>

class PropertiesEditorWidget;
class QScrollArea;

namespace Ui {
	class PropertiesEditorDockWidget;
}

class PropertiesEditorDockWidget : public QDockWidget
{
		Q_OBJECT

	public:
		explicit PropertiesEditorDockWidget(QWidget *parent = nullptr);
		~PropertiesEditorDockWidget() override;

		virtual void clear();
		virtual void apply();
		virtual void reset();
		bool addEditor (PropertiesEditorWidget *editor, int index = 0);
		QList<PropertiesEditorWidget *> editors() const;
		bool removeEditor (PropertiesEditorWidget *editor);
		QSize sizeHint() const override;

	protected:
		bool eventFilter(QObject *watched, QEvent *event) override;
		QList <PropertiesEditorWidget *> m_editor_list;

	private:
		void rememberHeight();
		void restoreHeight();
		void updateSizeConstraint();
		void fitScrollArea();
		bool isTabbed() const;
			/**
				The scroll area a widget stands in, on its way up to this
				dock's own contents -- 0 when it stands in none of them.
			*/
		QScrollArea *scrollAreaOf(QWidget *widget) const;

		Ui::PropertiesEditorDockWidget *ui;
		QList<QPointer<QDockWidget>> m_area_docks;
		QList<int> m_area_heights;
		bool m_restore_pending = false;
			// Floated while empty: grow to the editors when they come
		bool m_grow_when_filled = false;
};

#endif // SELECTIONPROPERTIESDOCKWIDGET_H
