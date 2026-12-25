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
#ifndef JOINTERMINALDIALOG_H
#define JOINTERMINALDIALOG_H

#include <QDialog>
#include <QPointer>
#include <QSharedPointer>
#include <QVector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QUndoCommand;
class RealTerminal;
class TerminalElement;

/**
 * @brief The JoinTerminalDialog class
 * Asks which terminal block a terminal symbol of a folio is one more
 * drawing of (issue #2136), and which clamping points of that block its
 * connection points are: the ones still free are proposed. The same join
 * as the terminal strip editor makes, without leaving the folio.
 */
class JoinTerminalDialog : public QDialog
{
		Q_OBJECT

	public:
		JoinTerminalDialog(TerminalElement *symbol, QWidget *parent = nullptr);

			///The terminals @p symbol may be joined to: those of its own
			///strip, or of every strip when it is in none
		static QVector<QSharedPointer<RealTerminal>> candidates(
				const TerminalElement *symbol);
			///Whether there is one, without looking for them all
		static bool canJoin(const TerminalElement *symbol);
			///The clamping points of the block of @p head that are taken:
			///the ones a wire lands on, and those named by a symbol that
			///has no wire yet
		static QVector<int> takenPoints(
				const QSharedPointer<RealTerminal> &head);
			///The first @p wanted clamping points of the block of @p head
			///that are free; fewer when its form has no more
		static QVector<int> freePoints(
				const QSharedPointer<RealTerminal> &head, int wanted);
			///The clamping points proposed for the connection points of
			///@p symbol on the block of @p head, in their order: free ones
			///for the wired connection points first. @p enough is set to
			///whether there was one for each that needs it.
		static QVector<int> proposedPoints(const TerminalElement *symbol,
				const QSharedPointer<RealTerminal> &head,
				bool *enough = nullptr);
			///The clamping points of the block of @p head that are taken
			///and @p symbol would be on too, with @p points in its
			///*Clamping points* field
		static QVector<int> takenTwice(const TerminalElement *symbol,
				const QSharedPointer<RealTerminal> &head,
				const QString &points);
			///The undo command joining @p symbol to @p head, with the
			///*Clamping points* field @p points (empty takes it away) and,
			///if @p take_label, the label of @p head; nullptr when they
			///cannot be joined
		static QUndoCommand *join(TerminalElement *symbol,
				const QSharedPointer<RealTerminal> &head,
				const QString &points, bool take_label);

		QSharedPointer<RealTerminal> chosen() const;
		QUndoCommand *command() const;

	private:
		void fill();
		void chosenChanged();
		void updateOk();
		void updateNote();

		QPointer<TerminalElement> m_symbol;
		QVector<QSharedPointer<RealTerminal>> m_candidates;
		QLineEdit *m_filter = nullptr;
		QTreeWidget *m_list = nullptr;
		QLineEdit *m_points = nullptr;
		QLabel *m_note = nullptr;
		QCheckBox *m_take_label = nullptr;
		QPushButton *m_ok = nullptr;
			///Said while the field has the points proposed with it
		QString m_too_few_for;
		QString m_too_few_points;
};

#endif // JOINTERMINALDIALOG_H
