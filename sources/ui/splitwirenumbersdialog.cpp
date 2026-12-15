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
#include "splitwirenumbersdialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QRadioButton>
#include <QVBoxLayout>

namespace {

/**
	@brief The SplitWirePreview class
	A wire cut by a symbol, with the numbers of its two sides. A number
	other than the old one is new: bold, in the highlight color. A click
	chooses the answer it shows.
*/
class SplitWirePreview : public QWidget
{
	public:
		SplitWirePreview(const QPair<QString, QString> &texts,
				 const QString &number, bool horizontal,
				 QRadioButton *button) :
			m_texts(texts),
			m_number(number),
			m_horizontal(horizontal),
			m_button(button)
		{
			const int text = qMax(textWidth(texts.first),
					      textWidth(texts.second));
			const int wire = qMax(60, text + 16);
			m_length = 2 * wire + symbol_length;
			setFixedSize(horizontal ? QSize(m_length + 20, 80)
						: QSize(110, m_length + 20));
		}

	protected:
		void paintEvent(QPaintEvent *) override
		{
				//As the folio is: black on white in any theme
			QPainter p(this);
			p.setRenderHint(QPainter::Antialiasing);
			p.setPen(QColor(200, 200, 200));
			p.setBrush(Qt::white);
			p.drawRect(rect().adjusted(0, 0, -1, -1));

				//Drawn along x, the texts above the wire; turned a
				//quarter for a vertical wire, whose top is then the
				//right end
			p.translate(rect().center());
			if (!m_horizontal)
				p.rotate(-90);
			const int half = m_length / 2;
			const int symbol = symbol_length / 2;
			p.setPen(QPen(Qt::black, 1.5));
			p.drawLine(-half, 0, half, 0);
			p.setBrush(Qt::NoBrush);
			p.drawRect(-symbol, -6, symbol_length, 12);
			const QString left = m_horizontal ? m_texts.first
							  : m_texts.second;
			const QString right = m_horizontal ? m_texts.second
							   : m_texts.first;
			drawText(&p, QRect(-half, -24, half - symbol, 20), left);
			drawText(&p, QRect(symbol, -24, half - symbol, 20), right);
		}

		void mousePressEvent(QMouseEvent *event) override
		{
			m_button->setChecked(true);
			event->accept();
		}

	private:
		static constexpr int symbol_length = 40;

		int textWidth(const QString &text) const
		{
			QFont bold = font();
			bold.setBold(true);
			return QFontMetrics(bold).horizontalAdvance(text);
		}

		void drawText(QPainter *p, const QRect &rect, const QString &text)
		{
			const bool is_new = text != m_number;
			QFont f = font();
			f.setBold(is_new);
			p->setFont(f);
			p->setPen(is_new ? QColor(0, 110, 200) : QColor(Qt::black));
			p->drawText(rect, Qt::AlignCenter, text);
		}

		const QPair<QString, QString> m_texts;
		const QString m_number;
		const bool m_horizontal;
		QRadioButton *m_button;
		int m_length = 0;
};

} // anonymous namespace

/**
	@brief SplitWireNumbersDialog::SplitWireNumbersDialog
	@param example : the wire the question is about
	@param parent
*/
SplitWireNumbersDialog::SplitWireNumbersDialog(const Example &example,
					       QWidget *parent) :
	QDialog(parent)
{
	setWindowTitle(tr("Numbers of a split wire"));
	auto *layout = new QVBoxLayout(this);

	QString text = tr("\"%1\" was put on wire %2 and parts it in two "
			  "potentials. Which numbers should the two sides take?")
			.arg(example.symbol, example.number);
	if (example.wires > 1)
		text += QLatin1Char('\n')
			+ tr("The answer goes for all %n wires it was put on.",
			     "", example.wires);
	auto *question = new QLabel(text, this);
	question->setTextFormat(Qt::PlainText);
	question->setWordWrap(true);
	layout->addWidget(question);

	m_one_side_rb = new QRadioButton(
		tr("One side keeps the number, the other gets a new one"), this);
	m_one_side_rb->setObjectName(QStringLiteral("m_one_side_rb"));
	m_one_side_rb->setChecked(true);
	m_both_sides_rb = new QRadioButton(
		tr("Both sides get new numbers"), this);
	m_both_sides_rb->setObjectName(QStringLiteral("m_both_sides_rb"));
	auto *answers = new QHBoxLayout();
	const QList<QPair<QRadioButton *, QPair<QString, QString>>> list {
		{m_one_side_rb, example.one_side},
		{m_both_sides_rb, example.both_sides}};
	for (const auto &answer : list)
	{
		auto *column = new QVBoxLayout();
		column->addWidget(answer.first);
		column->addWidget(new SplitWirePreview(answer.second, example.number,
						       example.horizontal,
						       answer.first),
				  0, Qt::AlignHCenter);
		column->addStretch();
		answers->addLayout(column);
	}
	layout->addLayout(answers);

	auto *note = new QLabel(
		tr("New numbers are blue. The side still joined to other wires "
		   "keeps the number, otherwise the top or left one. The other "
		   "wires of a side follow its number. Cancel leaves the number "
		   "on both sides."), this);
	note->setWordWrap(true);
	layout->addWidget(note);

	m_remember_cb = new QCheckBox(tr("Remember my choice"), this);
	m_remember_cb->setObjectName(QStringLiteral("m_remember_cb"));
	m_remember_cb->setToolTip(
		tr("Not asked again. The choice can be changed in the settings, "
		   "General page, Projects tab."));
	layout->addWidget(m_remember_cb);

	auto *buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);
}

/**
	@brief SplitWireNumbersDialog::choice
	@return the answer ticked
*/
QetSettings::SplitWireNumbers SplitWireNumbersDialog::choice() const
{
	return m_both_sides_rb->isChecked()
		? QetSettings::SplitWireNumbers::BothSides
		: QetSettings::SplitWireNumbers::OneSide;
}

/**
	@brief SplitWireNumbersDialog::remember
	@return true if the answer is for the next times too
*/
bool SplitWireNumbersDialog::remember() const
{
	return m_remember_cb->isChecked();
}

/**
	@brief SplitWireNumbersDialog::ask
	Ask, and store the answer as the setting if it is to be remembered
	@return the answer, SplitWireNumbers::Keep when cancelled
*/
QetSettings::SplitWireNumbers SplitWireNumbersDialog::ask(
		const Example &example, QWidget *parent)
{
	SplitWireNumbersDialog dialog(example, parent);
	if (dialog.exec() != QDialog::Accepted)
		return QetSettings::SplitWireNumbers::Keep;
	if (dialog.remember())
		QetSettings::setSplitWireNumbers(dialog.choice());
	return dialog.choice();
}
