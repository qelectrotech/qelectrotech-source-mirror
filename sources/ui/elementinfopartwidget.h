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
#ifndef ELEMENTINFOPARTWIDGET_H
#define ELEMENTINFOPARTWIDGET_H

#include <QWidget>

#include <functional>

class QCompleter;
class QStringListModel;

namespace Ui {
	class ElementInfoPartWidget;
}

/**
	@brief The ElementInfoPartWidget class
	gebruikt bij schema editor
	als men edit dit Element aanklikt
*/
class ElementInfoPartWidget : public QWidget
{
	Q_OBJECT

	//METHODS
	public:
		explicit ElementInfoPartWidget(
			QString key,
			const QString& translated_key,
			QWidget *parent = nullptr);
		~ElementInfoPartWidget() override;

		QString key () const {return key_;}
		QString text () const;
		bool hasAcceptableInput() const;
			/// The text is the ID of a device or a @p terminal: one with a
			/// reserved sign (ReservedSigns) is no acceptable input, unless
			/// it is the one there was
		void setIsId(bool is_id, bool terminal);
		void setText (const QString &);
		void setPlaceHolderText (const QString &text);
		QStringList suggestions () const;
		void setSuggestions (const QStringList &suggestions);
		void setFocusTolineEdit();
		void setEnabled(bool e);
		void setDisabled(bool d);
		void setEraseTextVisible (bool visible);
		void setEraseTextChecked (bool check);
		Qt::CheckState EraseTextCheckState ()const;
		void setMaterialButtonVisible (bool visible);
		void setUndoneByProject (const std::function<bool ()> &when);
		bool eventFilter(QObject *watched, QEvent *event) override;

	signals:
		void textEdited  (const QString & text);
		void textChanged (const QString & text);
		void editingFinished();
		void suggestionActivated(const QString &text);
		void materialButtonClicked();

		//ATTRIBUTES
	private slots:
		void on_m_erase_text_clicked();
		void editOnSeveralLines();
		
	private:
		QString refusal() const;

		Ui::ElementInfoPartWidget *ui;
		QString key_;
		bool m_show_erase = false;
		QCompleter *m_completer = nullptr;
		QStringListModel *m_suggestions_model = nullptr;
			/// Whether undo is that of the project once the text is entered
		std::function<bool ()> m_undone_by_project;
		bool m_is_id = false; ///< @sa setIsId()
		bool m_is_terminal = false;
		QString m_id_before;
};

#endif // ELEMENTINFOPARTWIDGET_H
