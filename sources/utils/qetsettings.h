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
#ifndef QETSETTINGS_H
#define QETSETTINGS_H

#include <Qt>
#include <QColor>
#include <QStringList>

/**
 *Interface to use QSettings in QElectroTech
 *Prefer use this namespace instead of directly QSettings
 *It's notably useful when some QSettings value are used in
 *different part of QElectroTech source code
 */
namespace QetSettings
{
	void setHdpiScaleFactorRoundingPolicy(const QString &policy_str);
	void setHdpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy policy);
	Qt::HighDpiScaleFactorRoundingPolicy hdpiScaleFactorRoundingPolicy(
			Qt::HighDpiScaleFactorRoundingPolicy default_policy = Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

	bool scriptingEnabled();
	void setScriptingEnabled(bool enabled);
	bool scriptingForcedByEnvironment();
	bool qetdbEnabled();
	void setQetdbEnabled(bool enabled);
	QString defaultProjectFormat();
	void setDefaultProjectFormat(const QString &format);
	QString saveAsStartFormat();
	bool workingCopyRecovery();
	void setWorkingCopyRecovery(bool enabled);
	bool liveAssistantEnabled();
	void setLiveAssistantEnabled(bool enabled);
	bool liveSkipStartWarning();
	void setLiveSkipStartWarning(bool skip);
	bool liveAskFirst();
	void setLiveAskFirst(bool ask);

		// Whether symbols with one label in one place are one device for the
		// duplicate check (off by default).
	bool duplicateLabelsByDesignation();
	void setDuplicateLabelsByDesignation(bool by_designation);

		// Whether labels differing only in letter case (K1, k1) are distinct
		// for the duplicate check.
	bool duplicateLabelsCaseSensitive();
	void setDuplicateLabelsCaseSensitive(bool sensitive);
		// Whether a wire number need only be unique within its folio's
		// plant (=) for the duplicate check. Off by default.
	bool duplicateLabelsSignalsByPlant();
	void setDuplicateLabelsSignalsByPlant(bool by_plant);

		// What the Check panel's "symbols with no wire" leaves out, besides
		// folio reports: folios with no wire at all (layouts, terminal
		// plans; on by default), strip terminals (on by default) and
		// auxiliary contacts (off by default).
	bool unwiredSymbolsSkipWirelessFolios();
	void setUnwiredSymbolsSkipWirelessFolios(bool skip);
	bool unwiredSymbolsSkipStripTerminals();
	void setUnwiredSymbolsSkipStripTerminals(bool skip);
	bool unwiredSymbolsSkipContacts();
	void setUnwiredSymbolsSkipContacts(bool skip);
	bool partNumberSkipContacts();
	void setPartNumberSkipContacts(bool skip);
	bool partNumberOrArticle();
	void setPartNumberOrArticle(bool either);
		// Whether the quick checks run after each edit and the status bar
		// tells what it brought in (LiveCheck). Off by default.
	bool checkWhileDrawing();
	void setCheckWhileDrawing(bool check);
		// Whether the status bar then counts what the drawing still lacks
		// as well: open wire ends, symbols with no wire or no part number.
		// Off by default.
	bool listUnfinishedWhileDrawing();
		// Whether the device type check also lists a part number which the
		// materials lists give another device type. Off by default.
	bool checkPartsFitDeviceTypes();
	void setCheckPartsFitDeviceTypes(bool check);
		// Whether folios of one plant with the same number are looked for in
		// every project that does not say otherwise. Off by default.
	bool checkFolioNumbers();
	void setCheckFolioNumbers(bool check);
	void setListUnfinishedWhileDrawing(bool list);

		// Whether a new folio takes the group and sub-group of the folio
		// before it. Off by default.
	bool newFolioTakesPreviousGroup();
	void setNewFolioTakesPreviousGroup(bool takes);
	bool foliosListedByGroup();
	void setFoliosListedByGroup(bool listed);
		// Whether placing a macro asks for its device labels, proposing the
		// next free ones. Off by default. A macro with a '?' always asks.
	bool askLabelsPlacingMacro();
	void setAskLabelsPlacingMacro(bool ask);
		// Whether placing a master, simple or terminal symbol asks its
		// label and its part number. Off by default.
	bool askLabelAndPartPlacingSymbol();
		// Whether the Label and part window opens once for the symbols
		// placed along a drag as well. Off by default.
	bool askLabelAndPartForRow();
	void setAskLabelAndPartForRow(bool ask);
		// Whether an ID typed for a device or a terminal is refused when it
		// holds a sign that separates the parts of a full ID (= + - / : and
		// others). Off by default.
	bool refuseReservedSigns();
	void setRefuseReservedSigns(bool refuse);
		// Whether a project can have a format, a title block and a plant
		// of its own for the sheets of its terminal plans. Off by default.
	bool stripPlanOwnSheet();
	void setStripPlanOwnSheet(bool own);
		// Whether a terminal plan too high for the sheet is placed in parts
		// of fewer terminals. Off by default.
	bool stripPlanSplitByHeight();
	void setStripPlanSplitByHeight(bool split);
		// Whether a terminal plan writes the type, the part number, the
		// length and the free cores of its cables. Off by default.
	bool stripCableDetailsShown();
	void setStripCableDetailsShown(bool show);
		// Whether a strip too long for the sheet is placed in parts that fit,
		// in a project without a break width of its own. Off by default.
	bool stripPlanSplitToSheet();
	void setStripPlanSplitToSheet(bool split);
		// Whether a terminal plan is placed with its wires and cables
		// inside the sheet, not its terminals alone. Off by default.
	bool stripPlanKeptOnSheet();
	void setStripPlanKeptOnSheet(bool keep);
		// Whether the list of the terminal block manager can be narrowed
		// by plant, location and name. Off by default.
	bool stripListFiltered();
	void setStripListFiltered(bool filter);
		// Whether the terminal block manager shows the part number of
		// the terminals and gives one to those selected. Off by default.
	bool stripTerminalsGivenPart();
	void setStripTerminalsGivenPart(bool give);
		// Whether the terminal block manager has buttons that move the
		// selected terminals within their strip. Off by default.
	bool stripTerminalsMovedByHand();
	void setStripTerminalsMovedByHand(bool move);
		// Whether a wire drawn by hand over a symbol without wires is cut by
		// it, as one a symbol is placed on. Off by default.
	bool drawnWireCutBySymbols();
	void setDrawnWireCutBySymbols(bool cut);
		// Whether a symbol being placed turns by itself where that puts its
		// terminals on the wire under it. Off by default.
	bool symbolTurnsToWire();
	void setSymbolTurnsToWire(bool turn);
		// Whether numbering the wires anew by a pattern also takes those
		// numbered from 1 up to the first number chosen. Off by default.
	bool renumberWiresBelowFirst();
	void setRenumberWiresBelowFirst(bool renumber);
		// Whether the Numbering menu has Renumber devices..., which numbers
		// the devices again by their labels alone. Off by default.
	bool renumberDevicesByLabel();
	void setRenumberDevicesByLabel(bool renumber);
		// Whether the Label and part window asks before a symbol takes the
		// label of another device. Off by default.
	bool askLabelInUse();
	void setAskLabelInUse(bool ask);
		// Whether the Label and part window asks before it takes a part
		// number no materials list has. Off by default.
	bool askUnknownPart();
	void setAskUnknownPart(bool ask);
		// Whether a two-point terminal given its label when placed has its
		// first point internal and its second external. Off by default.
	bool terminalsPlacedWithSides();
	void setTerminalsPlacedWithSides(bool sides);
		// Whether Reports name a terminal X1:2 by that alone, without the
		// pin a wire is on (X1:2:1). Off by default.
	bool terminalsWithoutPinInReports();
	void setTerminalsWithoutPinInReports(bool without);
		// Whether a terminal given the label X1:2 when it is placed goes in
		// the terminal strip X1, made when there is none. Off by default.
	bool terminalsJoinStripOfLabel();
	void setTerminalsJoinStripOfLabel(bool join);
		// Whether the copies of symbols and wires, pasted or on a duplicated
		// folio, get the next free labels and numbers. Off by default: they
		// have none, or the same ones.
	bool copiesGetNextIds();
	void setCopiesGetNextIds(bool next);
		// Whether the label of a terminal says which strip it is in: X1:2
		// relabelled X2:2 goes in X2, and moved to X2, or its strip renamed
		// X2, is relabelled X2:2. Off by default.
	bool terminalLabelNamesStrip();
	void setTerminalLabelNamesStrip(bool names);
	void setAskLabelAndPartPlacingSymbol(bool ask);

	/**
		What the two sides of a numbered wire are called once a symbol
		that parts its potential (a fuse, a contact) is put on it. By
		default both keep the number, as before this setting existed.
	*/
	enum class SplitWireNumbers {
		Keep,		///< Both sides keep the number
		Ask,		///< Ask each time
		FirstKeeps,	///< Only the top or left side keeps it
		SecondKeeps,	///< Only the bottom or right side keeps it
		BothNew		///< Both sides get a new one
	};
	SplitWireNumbers splitWireNumbers();
	void setSplitWireNumbers(SplitWireNumbers numbers);

		// Whether the cell of a position (cross references, a cell typed in
		// "Navigate to an element") counts from the drawn row and column
		// headers when one of them is hidden. Off by default, so existing
		// projects keep their positions.
	bool cellFromDrawnHeaders();
	void setCellFromDrawnHeaders(bool drawn);

	/**
		Which remembered folder a dialog that asks for a file starts in.
		Pictures and PDFs keep a folder each, every other file and folder
		dialog shares the third, so that a picture picked for a sheet
		does not send the script dialog to a picture folder.
	*/
	enum class FileDialog { Picture, Pdf, File };

	/**
		Whether a dialog that asks for a file or a folder starts in the
		folder the last one was picked from instead of the pictures or
		the documents folder. Off by default: the dialogs then start
		where they always did. Turning it off forgets the folders, so
		that nothing of the user's disk stays in the settings file.
	*/
	bool rememberLastDir();
	void setRememberLastDir(bool remember);

	/**
		@brief Folder the last file of @p which was picked from, empty
		when none was picked yet or rememberLastDir() is off.
		Recorded only while the setting is on: a user who never turned
		it on gets no path of theirs stored.
		@sa setLastDir
	*/
	QString lastDir(FileDialog which);
	void setLastDir(FileDialog which, const QString &dir);

	/**
		Whether a terminal strip draws the wires which end at it: one
		stub per terminal which has a wire of its own, going up from the
		strip like its cables go down, naming where the wire lands and
		saying what it is made of. Off by default, so that the projects
		drawn before it existed look the same.
	*/
	bool stripWiresShown();
	void setStripWiresShown(bool shown);
	bool stripCableCoreTargetsShown();
	bool stripReferencesOnOneLine();
	void setStripReferencesOnOneLine(bool one_line);
	bool stripHeaderFitsItsBox();
	void setStripHeaderFitsItsBox(bool fits);
	bool stripWireClampingPointsShown();
	void setStripWireClampingPointsShown(bool shown);
	bool stripWirePlacesShown();
	void setStripWirePlacesShown(bool shown);
	void setStripCableCoreTargetsShown(bool shown);

	/**
		Whether drawing a cable gives each wire the core of its colour
		or role (green-yellow to PE, blue to N, CableCoreRoles::assign())
		rather than the cores in the order the cable lists them (#2043).
		Off by default, so cables are drawn as before.
	*/
	bool cableCoresByRole();
	void setCableCoresByRole(bool by_role);

		// Whether the core colours of a cable go under its line when texts
		// are in the way above it. Off by default.
	bool cableCoresClearOfTexts();
	void setCableCoresClearOfTexts(bool clear);

	/**
		Whether a terminal strip is sorted by the label of its terminals
		("X1:2" before "X1:10") instead of the way the plan is drawn
		(folio by folio, then left to right). Used when a strip is made
		by the automatic assignment and by "Automatic position". Off by
		default: the plan order, which keeps N and PE where they are
		drawn.
	*/
	bool stripSortedByLabel();
	void setStripSortedByLabel(bool by_label);

	/**
		Whether a terminal list is ordered the way the plan is drawn
		(folio by folio, then left to right) within each terminal strip,
		instead of by label. What the checkbox of the dialog which makes
		or edits such a list was left at, so that the next list starts
		the way the last one was made. Off by default: by label.
	*/
	bool terminalListSortByPlan();
	void setTerminalListSortByPlan(bool by_plan);

	/**
		@brief Free-text drawing conventions for this installation (grid,
		flow direction, routing, tagging, grouping, ...), written once by
		the user and read by every AI assistant that connects -- live or
		headless -- through qet-assistant.json and qet.houseStyle().
		Empty when never set.
	*/
	QString houseStyle();
	void setHouseStyle(const QString &text);

	/**
		@brief The sheet (folio) background the diagram editors draw.

		Both halves are needed, not just the colour: with custom == false
		the sheet follows the system ("Couleur systeme") and the views are
		free to invert the lightness on a dark palette, while the very same
		#ffffff with custom == true is an explicit "always white" that
		must not be inverted. Storing only the colour would collapse the
		two on the next start.
	*/
	struct SheetBackground
	{
		QColor color;
		bool custom = false;
		/// Yellow symbols and red conductors on the sheet instead of one
		/// light ink (PaletteGraphicsView::setColoredInk()).
		bool colored_ink = false;
	};

	SheetBackground sheetBackground();
	void setSheetBackground(const SheetBackground &background);

	QStringList sheetBackgroundRecentColors();
	void setSheetBackgroundRecentColors(const QStringList &colors);
}

#endif // QETSETTINGS_H
