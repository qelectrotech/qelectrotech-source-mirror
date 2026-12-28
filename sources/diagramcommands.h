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
#ifndef DIAGRAM_COMMANDS_H
#define DIAGRAM_COMMANDS_H

#include "qetgraphicsitem/conductor.h"
#include "conductorprofile.h"
#include "borderproperties.h"
#include "undocommand/deleteqgraphicsitemcommand.h"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QUuid>

#include <utility>

class DiagramTextItem;
class IndependentTextItem;
class Element;

/**
	@brief The PasteDiagramCommand class
	This command pastes some content onto a particular diagram.
*/
class PasteDiagramCommand : public QUndoCommand {
	// constructors, destructor
	public:
	PasteDiagramCommand(Diagram *, const DiagramContent &,
			    QUndoCommand * = nullptr);
	~PasteDiagramCommand() override;
	private:
	PasteDiagramCommand(const PasteDiagramCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	/**
		Whether pasted elements which follow an element numbering are
		numbered by the paste (default true, if the preference allows it).
		Off for a caller which numbers them itself.
	*/
	void setAutoNumbering(bool enabled) {m_autonumber = enabled;}
	/**
		Whether the paste moves what was cut (CutPaste::isMove()): the
		label and the links are kept. Default false: it makes a copy.
	*/
	void setMove(bool move) {m_move = move;}
	static void eraseInformation(Diagram *diagram, Element *element);
	static void setInformation(Element *element, const DiagramContext &info);

	private:
	QSet<Element *> linkToFormerPartners(
			const QHash<Element *, QList<std::pair<QUuid, int>>> &links);

	// attributes
	private:
	/// pasted content
	DiagramContent content;
	/// diagram content is pasted onto
	Diagram *diagram;
	/// filter stating what kinds of items should be pasted
	int filter;
	/// prevent the first call to redo()
	bool first_redo;
	/// number the pasted elements which follow an element numbering
	bool m_autonumber = true;
	/// the paste moves what was cut, instead of copying it
	bool m_move = false;
	/// the cut the paste uses up, given back by undo
	QUuid m_cut;
};

/**
	@brief The CutDiagramCommand class
	This command cuts content from a particular diagram.
*/
class CutDiagramCommand : public DeleteQGraphicsItemCommand {
	// constructors, destructor
	public:
	CutDiagramCommand(Diagram *, const DiagramContent &,
			  QUndoCommand * = nullptr);
	~CutDiagramCommand() override;
	/// The mark the cut has on the clipboard, null for none (CutPaste)
	void setMark(const QUuid &cut) {m_cut = cut;}
	void undo() override;
	void redo() override;
	private:
	CutDiagramCommand(const CutDiagramCommand &);
	QPointer<QETProject> m_project;
	QUuid m_cut;
};

/**
	@brief The MoveConductorsTextsCommand class
	This command moves text items related to conductors
	on a particular diagram.
*/
class MoveConductorsTextsCommand : public QUndoCommand {
	// constructors, destructor
	public:
	MoveConductorsTextsCommand(Diagram *, QUndoCommand * = nullptr);
	~MoveConductorsTextsCommand() override;
	private:
	MoveConductorsTextsCommand(const MoveConductorsTextsCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	virtual void addTextMovement(ConductorTextItem *,
				     const QPointF &,
				     const QPointF &,
				     bool = false);
	
	private:
	void regenerateTextLabel();
	
	// attributes
	private:
	/// diagram the movement takes place on.
	Diagram *diagram;
	/// text items to be moved
	QHash<ConductorTextItem *, QPair<QPointF, bool> > texts_to_move_;
	/// prevent the first call to redo()
	bool first_redo;
};

/**
	@brief The SetAlignedTextCommand class
	New words in a centred or right-aligned free text. Setting the text as
	HTML, as ChangeDiagramTextCommand does, would align it left again, in a
	box as wide as the old words: this keeps the alignment, and keeps the
	middle or the right edge where it is. With @p fit (the script API), the
	text fits its width to its words from then on, and saves it; otherwise
	(Search and replace, the properties panel) it stays as it was, a text of
	the window keeping the automatic width the window gives it.
*/
class SetAlignedTextCommand : public QUndoCommand
{
	public:
		SetAlignedTextCommand(IndependentTextItem *item, const QString &text,
							  bool fit = false, QUndoCommand *parent = nullptr);
		void redo() override;
		void undo() override;
			//Typed one key at a time (the live properties panel): one step
		void setMergeable(bool merge) {m_merge = merge;}
		int id() const override {return m_merge ? 10001 : -1;}
		bool mergeWith(const QUndoCommand *other) override;

	private:
		QPointer<IndependentTextItem> m_item;
		Qt::Alignment m_alignment;
		QString m_text, m_old_text, m_old_html;
		bool m_was_html, m_did_fit, m_fit, m_merge = false;
		qreal m_old_document_width;
		QPointF m_old_pos;
};

/**
	@brief The ChangeDiagramTextCommand class
	This command modifies a text item.
*/
class ChangeDiagramTextCommand : public QUndoCommand {
	// constructors, destructor
	public:
	ChangeDiagramTextCommand(DiagramTextItem *,
				 const QString &before,
				 const QString &after,
				 QUndoCommand * = nullptr);
	~ChangeDiagramTextCommand() override;
	private:
	ChangeDiagramTextCommand(const ChangeDiagramTextCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	
	// attributes
	private:
	/// modified text item
	DiagramTextItem *text_item;
	/// former text
	QString text_before;
	/// new text
	QString text_after;
	/// prevent the first call to redo()
	bool first_redo;
	Diagram *diagram;
};

/**
	@brief The ChangeConductorCommand class
	This command changes a particular conductor.
*/
class ChangeConductorCommand : public QUndoCommand {
	// constructors, destructor
	public:
	ChangeConductorCommand(Conductor *, const ConductorProfile &,
			       const ConductorProfile &, Qt::Corner,
			       QUndoCommand * = nullptr);
	~ChangeConductorCommand() override;
	private:
	ChangeConductorCommand(const ChangeConductorCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	virtual void setConductorTextItemMove(const QPointF &, const QPointF &);
	
	// attributes
	private:
	/// changed conductor
	Conductor *conductor;
	/// profile before the change
	ConductorProfile old_profile;
	/// profile after the change
	ConductorProfile new_profile;
	/// Path type of the modified conductor
	Qt::Corner path_type;
	/// position of the text item before the change
	QPointF text_pos_before_mov_;
	/// position of the text item after the change
	QPointF text_pos_after_mov_;
	/// prevent the first call to redo()
	bool first_redo;
	Diagram *diagram;
};

/**
	@brief The ResetConductorCommand class
	This command resets conductor paths.
*/
class ResetConductorCommand : public QUndoCommand {
	// constructors, destructor
	public:
	ResetConductorCommand(const QHash<Conductor *,
			      ConductorProfilesGroup> &,
			      const QHash<Conductor *, Conductor::SavedRoute> &routed = {},
			      QUndoCommand * = nullptr);
	~ResetConductorCommand() override;
	private:
	ResetConductorCommand(const ResetConductorCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	
	// attributes
	private:
	/// impacted conductors along with their former profiles
	QHash<Conductor *, ConductorProfilesGroup> conductors_profiles;
	/// of these, the ones that remember a saved path, drawn now or not
	/// (Conductor::hasSavedRoute()), with that path
	QHash<Conductor *, Conductor::SavedRoute> routed_points;
	Diagram *diagram;
};



/**
	@brief The ChangeBorderCommand class
	This command changes the border properties of a particular diagram.
*/
class ChangeBorderCommand : public QUndoCommand {
	// constructors, destructor
	public:
	ChangeBorderCommand(Diagram *, const BorderProperties &,
			    const BorderProperties &, QUndoCommand * = nullptr);
	~ChangeBorderCommand() override;
	private:
	ChangeBorderCommand(const ChangeBorderCommand &);
	
	// methods
	public:
	void undo() override;
	void redo() override;
	
	// attributes
	private:
	/// modified diagram
	Diagram *diagram;
	public:
	/// properties before the change
	BorderProperties old_properties;
	/// properties after the change
	BorderProperties new_properties;
};

#endif
