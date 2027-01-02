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
#ifndef QET_PROJECT_H
#define QET_PROJECT_H

#include "drawinglayers/drawinglayers.h"
#include "devicetype/devicetype.h"
#include <functional>
#include "ElementsCollection/elementslocation.h"
#include "NameList/nameslist.h"
#include "project/projectpropertieshandler.h"
#include "project/textcolors.h"
#include "borderproperties.h"
#include "conductorproperties.h"
#include "dataBase/projectdatabase.h"
#include "dataBase/qetdbfile.h"
#include "properties/projectlanguages.h"
#include "properties/potentialtypes.h"
#include "properties/revisionlist.h"
#include "properties/definitionmarkstyle.h"
#include "properties/reportproperties.h"
#include "properties/xrefproperties.h"
#include "titleblock/templatescollection.h"
#include "titleblockproperties.h"
#include "wirehops.h"
#include "wiringrules.h"
#include "diagram.h"
#include <QPointer>
#include "autoNum/assignvariables.h"
#include "container/qetcontainerdb.h"
#include "container/qetzreader.h"
#include "projectlock.h"
#include "projectorigin.h"
#include "circuits/circuittype.h"
#include "qetunits.h"

#ifdef BUILD_WITHOUT_KF
#	include "ui/nokde/kautosavefile.h"
#else
#	include <KAutoSaveFile>
#endif

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QUuid>
#include <QVector>
#include <QFuture>

#include <array>
#include <memory>
#include <optional>

class WaitingContacts;
class Diagram;
class Element;
class ReportElement;
class ElementsLocation;
class QETResult;
class TitleBlockTemplate;
class MoveTitleBlockTemplatesHandler;
class NumerotationContext;
class QUndoStack;
class XmlElementCollection;
class QTimer;
class TerminalStrip;
class Cable;
class Bridge;
class Conductor;


#include <QColor>

struct GuideProperties {
	int orientation; // 0 = Horizontal, 1 = Vertical
	qreal position;
	QColor color;

	bool operator==(const GuideProperties &other) const {
		return orientation == other.orientation &&
		position == other.position &&
		color == other.color;
	}
	bool operator!=(const GuideProperties &other) const {
		return !(*this == other);
	}
};

/**
	This class represents a QET project. Typically saved as a .qet file, it
	consists in an XML document grouping 0 to n diagrams and embedding an elements
	collection. This collection enables users to export diagrams on remote
	machines without wondering whether required elements are available to them.
*/
class QETProject : public QObject
{
		friend class AddDiagramCommand;
		friend class NumberFoliosCommand;
		friend class RemoveDiagramCommand;
		Q_OBJECT
	public :
		//This enum lists possible states for a particular project.
		enum ProjectState {
			Ok                    = 0, /// no error
			FileOpenFailed        = 1, /// file opening failed
			XmlParsingFailed      = 2, /// XML parsing failed
			ProjectParsingRunning = 3, /// the XML content is currently being processed
			ProjectParsingFailed  = 4, /// the parsing of the XML content failed
			FileOpenDiscard       = 5  /// the user cancelled the file opening
		};

		Q_PROPERTY(bool autoConductor READ autoConductor WRITE setAutoConductor)
	Q_PROPERTY(bool autoBreakConductor READ autoBreakConductor WRITE setAutoBreakConductor)
	Q_PROPERTY(bool bridgesJoinPotential READ bridgesJoinPotential WRITE setBridgesJoinPotential)
	Q_PROPERTY(bool terminalsJoinByLabel READ terminalsJoinByLabel
			WRITE setTerminalsJoinByLabel)
	Q_PROPERTY(bool terminalSides READ terminalSides WRITE setTerminalSides)
	Q_PROPERTY(bool joinedTerminalsOneCircuit READ joinedTerminalsOneCircuit
			WRITE setJoinedTerminalsOneCircuit)

		// constructors, destructor
	public:
		QETProject (QObject *parent = nullptr);
		QETProject (const QString &path, QObject * = nullptr);
		QETProject (const QString &path, QetDbFile::OutsideEdit outside, QObject *parent = nullptr);
		QETProject (KAutoSaveFile *backup, QObject *parent=nullptr);
		QETProject (const QString &recovered, const QString &file_path, QObject *parent=nullptr);
		~QETProject() override;

		void autoLinkReportElements();
		void scheduleAutoLink();
		static QString starReportName(const ReportElement *report);
		QList<ReportElement *> starReportCandidates(const ReportElement *star);
		void reportKeySourceChanged(Conductor *conductor);
		void recheckReportKeys(Conductor *conductor);

	private:
		QETProject(const QETProject &);

		// methods
	public:
		ProjectPropertiesHandler& projectPropertiesHandler();
		projectDataBase *dataBase();
		QUuid uuid() const;
		QUuid derivedItemUuid(const QString &kind, const QString &key);
		QUuid renewedSharedUuid(int folio_index, int ordinal, const QUuid &uuid,
								const QUuid &folio_uuid);
		QByteArray containerPicture(const QString &file) const;
		ProjectState state() const;
		QString openError() const;
		QetDbFile::Repair qetdbRepair() const;
		QList<Diagram *> diagrams() const;
			//The folios whether their items are built or not
			//(lazy folios); diagrams() builds them
		QList<Diagram *> folios() const;
		bool deferringFolios() const {return m_deferring_folios;}
		int unloadedFolioCount() const;
		QList<Diagram *> builtFolios() const;
		QList<Diagram *> cableLabelFolios();
		QList<Diagram *> foliosWithWiresNotReconnected();
		void buildFolioToShow(Diagram *folio);
		void buildPartnerSymbols(const QList<Diagram *> &folios, const QSet<QUuid> &partners);
		void buildFoliosHolding(ElementData::Types kinds, bool free_only);
		QList<projectDataBase::FolioSymbol> unbuiltSymbols(ElementData::Types kinds,
														   bool free_only) const;
		Element *buildSymbol(const QUuid &symbol);
		void buildFoliosHoldingSymbols(const QSet<QUuid> &symbols);
		void buildFoliosCopiedIn(const QDomElement &fragment);
		void buildFoliosHoldingElement(const ElementsLocation &location);
		void buildFoliosHoldingTables();
		QSet<QUuid> symbolsOnUnbuiltFolios() const;
		QDomDocument folioXml(Diagram *folio);
		QSet<Diagram *> tableChainFolios(Diagram *folio) const;
		void loadFolios() const;
		void buildFolios(const QList<Diagram *> &folios) const;
		void setFolioBuildObserver(std::function<void(int, int)> observer);
		void folioLoaded(Diagram *folio);
		int folioIndex(const Diagram *) const;
		XmlElementCollection *embeddedElementCollection()const;
		TitleBlockTemplatesProjectCollection *embeddedTitleBlockTemplatesCollection();
		QString filePath();
		void setFilePath(const QString &);
		QString currentDir() const;
		QString pathNameTitle() const;
		QString title() const;
		QVersionNumber declaredQElectroTechVersion();
			/// Whether the project was last saved by a newer QElectroTech
			/// than this one: saving it here may lose what that version
			/// added (#1267, #1289)
		bool savedByNewerVersion() const;
			/// The user agreed, this session, to save it here all the same
		bool newerVersionSaveAccepted() const {return m_newer_version_save_accepted;}
		void acceptNewerVersionSave() {m_newer_version_save_accepted = true;}
		void setTitle(const QString &);

		/// Enable/disable the asynchronous crash-recovery backup for all
		/// projects.  Disabled by the headless CLI: the backup write runs on a
		/// background thread referencing the project, and a short-lived CLI
		/// process can destroy the project before the write finishes (crash).
		static void setBackupEnabled(bool enabled);
		static bool backupEnabled() {return m_backup_enabled;}

			/// Whether a folio is built only when it is needed, not all on
			/// opening (stage D6): yes, unless the
			/// environment variable QET_EAGER_FOLIOS=1 asks for every folio
			/// built on opening, as QElectroTech did before
		static bool lazyFolios();

		/// Number of crash-recovery snapshots kept per project, written in
		/// turn by writeBackup(), so one bad write cannot replace the only copy
		static constexpr int BackupGenerations = 3;

			///DEFAULT PROPERTIES
		BorderProperties defaultBorderProperties() const;
		void             setDefaultBorderProperties(const BorderProperties &);

		QList<GuideProperties> defaultGuides() const;
		void setDefaultGuides(const QList<GuideProperties> &guides);

		TitleBlockProperties defaultTitleBlockProperties() const;
		void                 setDefaultTitleBlockProperties(const TitleBlockProperties &);
		QString integrateTitleBlock(const TitleBlockProperties &titleblock);
		Diagram *addNewDiagramWith(const BorderProperties &border,
								   const TitleBlockProperties &titleblock,
								   int pos = -1);

		ConductorProperties defaultConductorProperties() const;
		void                setDefaultConductorProperties(const ConductorProperties &);

		QString defaultReportProperties() const;
		void    setDefaultReportProperties (const QString &properties);

		XRefProperties					defaultXRefProperties (const QString &type) const {return m_default_xref_properties[type];}
		QHash <QString, XRefProperties> defaultXRefProperties() const					  {return m_default_xref_properties;}
		void setDefaultXRefProperties(const QString& type, const XRefProperties &properties);
		void setDefaultXRefProperties(QHash <QString, XRefProperties> hash);

		QHash <QString, NumerotationContext> conductorAutoNum() const;
		QHash <QString, NumerotationContext> elementAutoNum() const;
		QHash <QString, NumerotationContext> folioAutoNum() const;
		void addConductorAutoNum (const QString& key, const NumerotationContext& context);
		void addElementAutoNum (const QString& key, const NumerotationContext& context);
		void addFolioAutoNum     (const QString& key, const NumerotationContext& context);
		void removeConductorAutoNum (const QString& key);
		void removeElementAutoNum (const QString& key);
		void forgetFolioCounters(const QString &key,
					 autonum::FolioCounterOwner owner);
		void removeFolioAutoNum (const QString& key);
		NumerotationContext conductorAutoNum(const QString &key) const;
		NumerotationContext folioAutoNum(const QString &key)     const;
		NumerotationContext elementAutoNum(const QString &key);

		QString conductorAutoNumFormula(const QString& key) const; //returns Formula
		QString conductorCurrentAutoNum() const;
		void setCurrentConductorAutoNum(QString autoNum);

		QString elementAutoNumFormula(const QString& key) const;
		QString elementAutoNumCurrentFormula() const;
		QString elementCurrentAutoNum() const;
		void setCurrrentElementAutonum(QString autoNum);

			/// The cable numbering rule. Only one of them is ever kept:
			/// a cable is numbered by one rule and that is all there is,
			/// so the hash holds a single entry (see the cable tab of
			/// the automatic numbering pages).
		QHash <QString, NumerotationContext> cableAutoNum() const;
		void addCableAutoNum    (const QString& key, const NumerotationContext& context);
		void removeCableAutoNum (const QString& key);
		NumerotationContext cableAutoNum(const QString &key) const;

		QString cableAutoNumFormula(const QString& key) const;
		bool hasCableAutoNum() const;
		QString cableCurrentAutoNum() const;
		void setCurrentCableAutoNum(QString autoNum);
			/**
				Which axis the cables of the project are laid out along
				when the whole project is numbered again: true (the
				default) for the X axis, so the leftmost cable of a folio
				comes first, false for the Y axis, so the topmost does.
				It belongs to the numbering and is written into the
				project file next to the rule itself.
			*/
		bool cableXAxisFirst() const;
		void setCableXAxisFirst(bool x_axis_first);
			/**
				Whether the cable tool asks this project whether a
				numbering rule should be defined, when he is picked up
				and the project has none. Saying no in that question is
				remembered with the project rather than in the program
				settings, so one project saying no does not silence
				every other one -- each project asks again until it
				has answered for itself, and taking the rule away
				brings the question back (see the cable tab of the
				project properties and the numbering window).
			*/
		bool cableAskNumbering() const;
		void setCableAskNumbering(bool ask);
			/**
				The name the single cable numbering rule is kept under.
				Fixed and never translated: it is a key which goes into
				the settings and into the project file, so it must read
				the same whatever language the program runs in.
			*/
		static QString cableAutoNumRuleName();
			//Identity of the element numbering schemes. The title is the
			//name shown to the user and the lookup key of the API; the uuid
			//is what an element's ELMT_FORMULA_ID refers to, so a scheme can
			//be renamed or edited without its elements losing track of it.
		void addElementAutoNum(const QString &key,
							   const NumerotationContext &context,
							   const QUuid &id);
		QUuid elementAutoNumId(const QString &title) const;
		QString elementAutoNumTitle(const QUuid &id) const;
		bool renameElementAutoNum(const QString &old_title, const QString &new_title);
		QString elementAutoNumNameClash(const QString &name,
										const QString &ignored_title = QString()) const;
		static QString normalizedAutoNumName(const QString &name);
		QVector<Element *> elementsUsingElementAutoNum(const QString &title) const;
			/// A placed symbol's numbering, whether its folio is built or
			/// not (lazy folios): what is asked of every symbol of the
			/// project when one is numbered
		struct SymbolNumbering {
			const Element *element = nullptr; ///< null on a folio not built
			QString label;
			QString formula;
			QUuid scheme;   ///< the element numbering scheme it follows
			autonum::sequentialNumbers sequence;
			bool numbered = false; ///< neither a slave nor a report
				/// The label is the ID of the device a contact waits for
			bool waits = false;
		};
		QList<SymbolNumbering> symbolNumbering() const;

		/**
		 * @brief Renumber existing elements by element autonumbering scheme.
		 *
		 * Elements follow a scheme by its uuid (QETInformation::ELMT_FORMULA_ID),
		 * see elementsUsingElementAutoNum().
		 *
		 * If @p scheme_title is empty, all schemes are renumbered.
		 * If @p scheme_title is non-empty, only that scheme is renumbered.
		 *
		 * The operation is undoable.
		 */
		void renumberElementsBySchemeTitle(const QString &scheme_title = QString());

			//Element
		void freezeExistentElementLabel(bool freeze, int from, int to);
		void freezeNewElementLabel(bool freeze, int from, int to);
		bool isFreezeNewElements();
		void setFreezeNewElements(bool);

			//Conductor
		void freezeExistentConductorLabel(bool freeze, int from, int to);
		void freezeNewConductorLabel(bool freeze, int from, int to);
		bool isFreezeNewConductors();
		void setFreezeNewConductors(bool);

		bool autoConductor () const;
		bool autoBreakConductor () const;
		bool autoElement () const;
		bool autoFolio () const;
		void setAutoConductor (bool ac);
		WireHops::Mode wireHops() const;
		void setWireHops(WireHops::Mode mode);
		bool uprightSymbolTexts() const;
		void setUprightSymbolTexts(bool upright);
		bool designationLeftOrAbove() const;
		void setDesignationLeftOrAbove(bool on);
		bool contactsIecWay() const;
		void setContactsIecWay(bool on);
		bool plantAndLocationInherited() const;
		void setPlantAndLocationInherited(bool inherited);
		bool keepsWireShapes() const;
		void setKeepsWireShapes(bool keep);
		bool wiresTurnAtTerminals() const;
		void setWiresTurnAtTerminals(bool turn);
		bool keepsWireRoutes() const;
		void setKeepsWireRoutes(bool keep);
			/// The colors of the cable texts and terminal strip labels,
			/// black unless chosen
		const TextColors &textColors() const { return m_text_colors; }
		void setTextColors(const TextColors &colors);
			/// What the label field of a symbol shows: its label only, or
			/// its IEC 81346 reference designation, short or full
		enum class DesignationDisplay {Label, Short, Full};
			/// The standard the project is drawn to (#1289, #1878 C6). It
			/// changes nothing by itself: features check it. AsBefore is
			/// a project as it always was, the default.
		enum class DrawingStandard {AsBefore, Iec, Nfpa};
		DrawingStandard drawingStandard() const;
			/// What the project stores, as typed: "iec", "nfpa", empty for
			/// As before, or a value this QElectroTech does not know
			/// (kept as it is, read as AsBefore)
		QString drawingStandardText() const;
		void setDrawingStandard(DrawingStandard standard);
		static QString drawingStandardName(DrawingStandard standard);
		static DrawingStandard drawingStandardFromName(const QString &name, bool *known = nullptr);
			/// What a pixel of the drawing means on paper: nothing fixed
			/// (Px, the project as it always was, the default), or
			/// 10 px = M (Mm), see docs/mm-scale.md and moduleMm().
		enum class Scale {Px, Mm};
		Scale scale() const;
			/// What the project stores, as typed: "mm", empty for Px, or a
			/// value this QElectroTech does not know (kept as it is, read
			/// as Px)
		QString scaleText() const;
		void setScale(Scale scale);
		static QString scaleName(Scale scale);
		static Scale scaleFromName(const QString &name, bool *known = nullptr);
			/// The module M of IEC 61082-1 in mm (5.7.3.2), the length of
			/// the 10 px grid step on paper in a project drawn to scale
			/// (Scale::Mm): 1.8, 2.0, 2.5 (the default), 3.5 or 5.0. A
			/// value this QElectroTech does not know is kept as typed and
			/// read as 2.5. Means nothing in a project of Scale::Px.
		qreal moduleMm() const;
			/// What the project stores, as typed: "1.8", "2.0", "3.5",
			/// "5.0", empty for 2.5, or a value this QElectroTech does not
			/// know
		QString moduleText() const;
		void setModuleMm(qreal module_mm);
			/// Pixels per millimetre of paper, 10 / moduleMm(). Only for
			/// a project of Scale::Mm: the caller decides what Px means.
		qreal pxPerMm() const;
			/// Pixels per millimetre of paper for a caller that has a
			/// pixel project to keep as it was: pxPerMm() for Scale::Mm,
			/// 0 for Scale::Px. A caller tests it for > 0 and keeps its
			/// own pixel fallback.
		qreal paperPxPerMm() const;
			/// The project properties that hold the drawing standard, the
			/// drawing scale and the module M, as they are stored in the file
		static QString drawingStandardKey();
		static QString drawingScaleKey();
		static QString drawingModuleKey();
		static QString wireTextsClearKey();
			/// Whether a wire text placed automatically is slid along
			/// its wire off the other wires (IEC 61082-1, 7.1.3.5); off as
			/// before. Stored only when on.
		bool wireTextsClear() const;
		void setWireTextsClear(bool on);
		static QString symbolIsoWidthsKey();
			/// The project variables of the ISO 7200 document fields, in
			/// the order Project properties shows them: legal owner,
			/// document number, document type, document status and
			/// approved by. They are the names the shipped ISO 7200 title
			/// blocks read (%{owner}, %{code}, …), so a title block shows
			/// them on every folio that does not set its own.
		static QStringList documentFieldKeys();
			/// Whether the project draws the line weights of its symbols
			/// at the widths of ISO 128-20 (0.25, 0.5 and 1.0 mm) in a
			/// project drawn to scale; off as before. Stored only when on.
		bool symbolIsoWidths() const;
		void setSymbolIsoWidths(bool on);
			/// The pixels per millimetre the symbol weights are drawn at
			/// when they are in mm: pxPerMm() for a project drawn to
			/// scale that asks for it, else 0 (1, 2 and 5 px)
		qreal symbolWeightsPxPerMm() const;
		static QList<qreal> modulesMm();
		static QString moduleName(qreal module_mm);
		static qreal moduleFromName(const QString &name, bool *known = nullptr);
		DesignationDisplay designationDisplay() const;
		void setDesignationDisplay(DesignationDisplay display);
		bool followDeviceTypes() const;
		void setFollowDeviceTypes(bool follow);
		bool contactsFollowId() const;
		void setContactsFollowId(bool follow);
		const ProjectLanguages &languages() const {return m_languages;}
		void setLanguages(const ProjectLanguages &languages);
		const PotentialTypes &potentialTypes() const {return m_potential_types;}
			/// The project's revision history (#1295, rule 2)
		const RevisionList &revisions() const {return m_revisions;}
		void setRevisions(const RevisionList &revisions);
			/// @p folio is about to be edited through the undo stack: an
			/// open revision ticks it (#2069)
		void folioAboutToBeEdited(Diagram *folio);
			/// The items edited in the open revision, by uuid as
			/// QUuid::toString(); none without an open revision (#2069)
		const QSet<QString> &openRevisionItems() const {return m_open_revision_items;}
		void setPotentialTypes(const PotentialTypes &potential_types);
			/// The type new wires are drawn with, chosen on the toolbar.
			/// Kept while the project is open, never saved
		QString nextPotentialType() const;
		void setNextPotentialType(const QString &name);
		bool applyNextPotentialType(ConductorProperties &properties) const;
			/// How the definition marks of this project's conductors
			/// are drawn; carried by the project, so it looks the
			/// same wherever it is opened
		const DefinitionMarkStyle &definitionMarkStyle() const {return m_definition_mark_style;}
		void setDefinitionMarkStyle(const DefinitionMarkStyle &style);
			/// The type @p wire takes from the source terminals of its
			/// potential, in the mode that draws from them; empty otherwise
		QString derivedPotentialType(const QUuid &wire);
			/// Work the types from the sources out again once control
			/// returns, or at the next derivedPotentialType(): after an
			/// edit, a new list or mode, or opening. Nothing in other modes.
		void scheduleDerivedPotentialTypes();
		QStringList translatableTexts();
			/// The values the "number format 1 - Plant" parts of the
			/// conductor numbering @p scheme last gave in @p plant, one
			/// per such part; empty when none was given there yet
		QStringList conductorPlantCounter(const QString &scheme, const QString &plant) const;
		void setConductorPlantCounter(const QString &scheme, const QString &plant,
									  const QStringList &values);
			/// Every plant counter: numbering scheme, then plant
		QHash<QString, QHash<QString, QStringList>> conductorPlantCounters() const
				{return m_conductor_plant_counters;}
		void renameConductorPlantCounters(const QString &from, const QString &to);
			/// The device types this project keeps (<devicetypes>), by name
		QList<DeviceType> deviceTypes() const {return m_device_types.values();}
		DeviceType deviceType(const QString &name) const {return m_device_types.value(name);}
		void setDeviceType(const DeviceType &type);
			/// The named layers of the project's free drawing
		const DrawingLayers::Set &drawingLayers() const {return m_drawing_layers;}
		void setDrawingLayers(const DrawingLayers::Set &layers);
		void ensureDrawingLayer(const QString &name);
		void removeDeviceType(const QString &name);
		bool chainedReports() const;
		void setChainedReports(bool enable);
			/// The last cut, until it is pasted or undone (CutPaste)
		QUuid pendingCut() const {return m_pending_cut;}
		void setPendingCut(const QUuid &cut) {m_pending_cut = cut;}
		bool hasChainedReportsAttribute() const;
			/// What two folio reports must share to be chained together
			/// (reportMatchKey()): the label each of them carries, or the
			/// function of the wire its terminal holds
		enum class ReportLinkKey { Label, Function };
			/// What a project writes for its key in the file, and reads
		static QString reportLinkKeyToString(ReportLinkKey key);
		static ReportLinkKey reportLinkKeyFromString(const QString &name);
		ReportLinkKey chainedReportsKey() const;
		void setChainedReportsKey(ReportLinkKey key);
			/// Whether this project chains its folio reports by the
			/// function of the wire each of them holds: what is new in
			/// this change happens only then
		bool chainsByWireFunction() const;
			/// While held, a wire put on a folio or taken off it says
			/// nothing about the chained folio reports: the wire of a copy
			/// set aside for a save (DiagramEventInterface::setAside())
		void holdReportKeys(bool hold) {m_report_keys_held = hold;}
			/// Take away the folio report links of the potential
			/// @p conductor is in, when this project chains by the wire
			/// function: a name written over the potential stays on its
			/// folio, and the chaining makes the links again
			/// (reportKeySourceChanged). Nothing in a project chaining by
			/// the label, or not at all: its links are nobody's to take
			/// away (Conductor::setPropertyToPotential)
		void dissolveReportLinksOfPotential(Conductor *conductor);
			/// The folio report links of the potentials of @p wires: each
			/// pair of reports a link joins, in the order they are found
			/// (DissolveReportLinksCommand)
		QList<QPair<Element *, Element *>> reportLinksOfPotential(
				const QList<Conductor *> &wires) const;
			/// Take away every folio report link of this project
		void dissolveReportLinks();
			/// Draw every report's texts as its link state says
		void refreshReportTexts();
		bool terminalLabelSplit() const;
		void setTerminalLabelSplit(bool split);
		bool terminalsNumberOnly() const;
		void setTerminalsNumberOnly(bool number_only);
		bool terminalNameHidden() const;
		WiringRules::Settings wiringRules() const;
		WiringRules::Settings projectWiringRules() const;
		void setWiringRules(const WiringRules::Settings &rules);
		void setAutoBreakConductor (bool abc);
		bool liveAutoConnect() const;
		void setLiveAutoConnect(bool on);
			/// The label of each terminal strip at its first terminal on
			/// every folio (TerminalStripLabels), off by default
		bool terminalStripLabelsShown() const { return m_terminal_strip_labels; }
		void setTerminalStripLabelsShown(bool shown);
			/// The bridges of the terminal strip editor drawn between
			/// their terminals on every folio (TerminalStripLabels), off
			/// by default
		bool terminalStripBridgesShown() const { return m_terminal_strip_bridges; }
		void setTerminalStripBridgesShown(bool shown);
			/// Terminals joined by a bridge -- of the terminal strip editor
			/// or drawn on a folio -- are one potential, as if a wire ran
			/// between them: one wire number, and edits made to the whole
			/// potential cross the bridge (relatedPotentialTerminal()).
			/// Off by default: a bridge is then what it always was (#2048)
		bool bridgesJoinPotential() const { return m_bridges_join_potential; }
		void setBridgesJoinPotential(bool join);
			///Terminals with the same label are joined as one terminal
			///block drawn on several folios when they are assigned to a
			///strip (issue #2136). Off by default: labels change with the
			///numbering, so a join follows a label only on demand.
		bool terminalsJoinByLabel() const { return m_terminals_join_by_label; }
		void setTerminalsJoinByLabel(bool join);
			/// Each connection point of a terminal is on the internal or
			/// the external side of its strip, or takes a jumper
			/// (RealTerminal::sideOf()): the terminal list and the drawn
			/// plans follow it. Off by default: nothing reads the sides
			/// then, and lists and plans are what they always were.
		bool terminalSides() const { return m_terminal_sides; }
		void setTerminalSides(bool sides);
			/// Whether the symbols joined as one terminal are one potential
			/// (issue #2136), without a wire or a bridge between them; off
			/// by default
		bool joinedTerminalsOneCircuit() const {
			return m_joined_terminals_one_circuit; }
		void setJoinedTerminalsOneCircuit(bool one);
			/// Show again one wire text per potential on the folios that ask
			/// for it: what is one potential changed without a wire doing so
		void refreshPotentialTexts();
			/// The same soon, once for a run of changes to the strips;
			/// nothing unless joined terminals or bridges join the circuit
		void queuePotentialTexts();
		void setAutoElement (bool ae);
		void autoFolioNumberingNewFolios ();
		void autoFolioNumberingSelectedFolios(int, int, const QString&);
		ProjectOrigin::Mode origin() const;
		void setOrigin(ProjectOrigin::Mode mode);

		QDomDocument toXml(QHash<int, QByteArray> *kept_folios = nullptr,
						   QStringList *kept_parts = nullptr);
		static QString spliceKeptFolios(QString text, const QHash<int, QByteArray> &kept_folios);
		bool close();
		QETResult write(bool overwrite_changed = false);
		void rememberDiskState(const QByteArray *content = nullptr, const QByteArray *hash = nullptr);
		bool changedOnDisk(QDateTime *when = nullptr) const;
		bool isReadOnly() const;
			/// Read-only for its file: opened read-only, or not writable
		bool isFileReadOnly() const;
			/// Locked by its revisions (#2069): the last one is closed
			/// and none is open. It can be saved, not edited
		bool isRevisionLocked() const;
			/// Opened from a .qetz of a later format (opened read-only)
		bool isFromLaterVersion() const {return m_from_later_version;}
		void setReadOnly(bool);
			/// The lock sidecar this session holds on the project file, if any
		ProjectLock *lock() const {return m_lock.get();}
		void setLock(std::unique_ptr<ProjectLock> lock);
		void setOpenedReadOnlyByLock(bool by_lock);
		bool isEmpty() const;
		ElementsLocation importElement(ElementsLocation &location);
			/// An embedded element and the element of a collection it was taken from
		struct OutdatedElement {
			ElementsLocation embedded;
			ElementsLocation source;
		};
		QList<OutdatedElement> outdatedElements() const;
		void updateElement(const OutdatedElement &element, bool follow_moved_origin = false);
		QString integrateTitleBlockTemplate(const TitleBlockTemplateLocation &, MoveTitleBlockTemplatesHandler *handler);
		bool usesElement(const ElementsLocation &) const;
		QList <ElementsLocation> unusedElements() const;
		QList<ElementsLocation> unbuiltFolioElements() const;
		bool unbuiltFolioHasTables(Diagram *folio) const;
		bool folioHoldsTablesOrSymbols(Diagram *folio) const;
		bool usesTitleBlockTemplate(const TitleBlockTemplateLocation &);
		bool projectWasModified();
		bool projectOptionsWereModified();
		DiagramContext projectProperties();
		DiagramContext projectWideProperties();
		void setProjectProperties(const DiagramContext &);
		void setUnshownProjectProperties(const DiagramContext &);
		QUndoStack* undoStack() {return m_undo_stack;}

		QVector<TerminalStrip *> terminalStrip() const;
		TerminalStrip * newTerminalStrip(QString installation = QString(), QString location = QString(), QString name = QString());
		bool addTerminalStrip(TerminalStrip *strip);
		bool removeTerminalStrip(TerminalStrip *strip);

		QVector<Cable *> cables() const;
		Cable *newCable();
		bool addCable(Cable *cable);
		bool removeCable(Cable *cable);

			/// The circuit types and instances (IEC 61082-1 11.2,
			/// discussion #2207): what <circuits> holds
		const CircuitSet &circuits() const {return m_circuits;}
		void setCircuits(const CircuitSet &circuits);
			/// Every item an instance draws, by uuid, with its instance's
			/// uuid (CircuitSet::itemInstances()), kept until the circuits
			/// change: the menus ask at each change of selection
		const QHash<QUuid, QUuid> &circuitItemInstances() const {return m_circuit_items;}

		QVector<Bridge *> bridges() const;
		Bridge *newBridge();
		bool addBridge(Bridge *bridge);
		bool removeBridge(Bridge *bridge);
		Diagram *diagramByUuid(const QUuid &uuid);

	public slots:
		Diagram *addNewDiagram(int pos = -1);
		void removeDiagram(Diagram *);
		void diagramOrderChanged(int, int);
		void setModified(bool);

	signals:
		void projectFilePathChanged(QETProject *, const QString &);
		void projectTitleChanged(QETProject *, const QString &);
		void projectInformationsChanged(QETProject *);
			/// The revision list changed (setRevisions())
		void revisionsChanged();
			/// contactsFollowId() changed
		void contactsFollowIdChanged();
		void diagramAdded(QETProject *, Diagram *);
		void diagramRemoved(QETProject *, Diagram *);
		void projectModified(QETProject *, bool);
		void undoStackIndexChanged(int index);
			/// A setting of the project was stored, or one of the
			/// application its checks go by was changed
		void settingsChanged();
		void projectDiagramsOrderChanged(QETProject *, int, int);
			/// The sides of the terminals are read, or not any more
			/// (setTerminalSides())
		void terminalSidesChanged();
		void diagramUsedTemplate(TitleBlockTemplatesCollection *, const QString &);
		void readOnlyChanged(QETProject *, bool);
		void reportPropertiesChanged(const QString &old_str, const QString &new_str);
		void XRefPropertiesChanged ();
		void addAutoNumDiagram();
		void elementAutoNumAdded(QString name);
		void elementAutoNumRemoved(QString name);
		void conductorAutoNumAdded();
		void conductorAutoNumRemoved();
		void folioAutoNumAdded();
			/// A numerotation context's *values* changed -- as happens every
			/// time an element or conductor consumes the next number, not
			/// only when a rule is added or removed. Deliberately separate
			/// from the *Added/*Removed signals above, which make listeners
			/// rebuild their rule lists; this one just says "re-read me".
		void autoNumContextUpdated();
		void folioAutoNumRemoved();
		void defaultTitleBlockPropertiesChanged();
			/// The definition marks of this project are drawn
			/// another way from now on
		void definitionMarkStyleChanged();
			/// The terminals show their label another way from now on
			/// (terminalLabelSplit(), terminalsNumberOnly())
		void terminalLabellingChanged();
		void conductorAutoNumChanged();
			/// A cable joined or left this project. Views over the
			/// cables -- the cable list table -- listen to both to work
			/// their rows out again; during a load the cables arrive one
			/// signal at a time, long after the folios were read.
		void cableAdded(Cable *cable);
		void circuitsChanged();
		void cableRemoved(Cable *cable);
			/// A bridge joined or left this project. Views over the
			/// bridges listen to both to work their rows out again.
		void bridgeAdded(Bridge *bridge);
		void bridgeRemoved(Bridge *bridge);
			/// A terminal strip joined or left this project. Views over
			/// the strips -- the terminal list table -- listen to both to
			/// work their rows out again; during a load the strips arrive
			/// one signal at a time, after the folios were read.
		void terminalStripAdded(TerminalStrip *strip);
		void terminalStripRemoved(TerminalStrip *strip);

	private slots:
		void updateDiagramsFolioData();
		void updateDiagramsTitleBlockTemplate(TitleBlockTemplatesCollection *, const QString &);
		void removeDiagramsTitleBlockTemplate(TitleBlockTemplatesCollection *, const QString &);
		void usedTitleBlockTemplateChanged(const QString &);
		/* Deliberately does NOT touch m_modified: m_modified /
		 * setModified() track project-OPTIONS changes only (see
		 * projectOptionsWereModified()), which have no undo
		 * entry and so must stay set until an explicit write().
		 * Diagram-content changes are tracked by the undo
		 * stack's own clean index instead, and projectWasModified()
		 * already ORs the two together -- that combined value is
		 * what actually answers "does this project have unsaved
		 * changes", so re-derive and broadcast it here on every
		 * clean/dirty transition (covering, in particular, an
		 * Undo that walks the stack back to its clean index).
		 * Latching m_modified itself to the undo stack's dirty
		 * state, the way this slot did before, is a one-way trap:
		 * cleanChanged(true) would never come back through here
		 * to un-set it, so a plain content edit stayed marked as
		 * unsaved even after being fully undone. */
		void undoStackChanged (bool /*a*/) {
			emit projectModified(this, projectWasModified());
		}

	private:
		void watchTerminalStrip(TerminalStrip *strip, bool watch = true);
		bool stampSaved();
		void readProjectXml(QDomDocument &xml_project);
		void fillDerivedUuids(QDomDocument &xml_project);
		void renewSharedTableUuids(QDomDocument &xml_project);
		void readDiagramsXml(QDomDocument &xml_project);
		void readElementsCollectionXml(QDomDocument &xml_project);
		void readProjectPropertiesXml(QDomDocument &xml_project);
		void readDefaultPropertiesXml(QDomDocument &xml_project);
		void readTerminalStripXml(const QDomDocument &xml_project);
		void readCableXml(const QDomDocument &xml_project);
		void readBridgeXml(const QDomDocument &xml_project);
		void readUsageXml(QDomDocument &xml_project);
		void readWireHopsXml(QDomDocument &xml_project);
		void readAutoConductorXml(QDomDocument &xml_project);
		void readOriginXml(QDomDocument& xml_project);
		void readSymbolTextsXml(QDomDocument &xml_project);
		void readDesignationSideXml(QDomDocument &xml_project);
		void readContactDirectionXml(QDomDocument &xml_project);
		void readPlantLocationXml(QDomDocument &xml_project);
		void readWireShapesXml(QDomDocument &xml_project);
		void readWireEndsXml(QDomDocument &xml_project);
		void readWireRoutesXml(QDomDocument &xml_project);
		void readDesignationDisplayXml(QDomDocument &xml_project);
		void readDeviceTypeRulesXml(QDomDocument &xml_project);
		void readContactIdsXml(QDomDocument &xml_project);
		void readLanguagesXml(QDomDocument &xml_project);
		void readPotentialTypesXml(QDomDocument &xml_project);
		void readRevisionsXml(QDomDocument &xml_project);
		void readChainedReportsXml(QDomDocument &xml_project);
		void readConductorPlantCountersXml(QDomDocument &xml_project);
		void readDeviceTypesXml(QDomDocument &xml_project);
		void readDrawingLayersXml(QDomDocument &xml_project);
		void readTerminalLabelSplitXml(QDomDocument &xml_project);
		void readWiringRulesXml(QDomDocument &xml_project);
		void readDefinitionMarkStyleXml(QDomDocument &xml_project);

		void writeProjectPropertiesXml(QDomElement &);
		void writeDefaultPropertiesXml(QDomElement &);
		void storeSettings();
	public:
			/// Also what projectDataBase::toDocument() writes the numbering with
		static void writeNumberingXml(const projectDataBase::Numbering &numbering,
									  QDomElement &xml_element);
	private:
		void writeUsageXml(QDomElement &);
		void writeWireHopsXml(QDomElement &);
		void writeAutoConductorXml(QDomElement &);
		void writeOriginXml(QDomElement&);
		void writeSymbolTextsXml(QDomElement &);
		void writeDesignationSideXml(QDomElement &);
		void writeContactDirectionXml(QDomElement &);
		void writePlantLocationXml(QDomElement &);
		void writeWireShapesXml(QDomElement &);
		void writeWireEndsXml(QDomElement &);
		void writeWireRoutesXml(QDomElement &);
		void writeDesignationDisplayXml(QDomElement &);
		void writeDeviceTypeRulesXml(QDomElement &);
		void writeContactIdsXml(QDomElement &);
		void writeLanguagesXml(QDomElement &);
		void writePotentialTypesXml(QDomElement &);
		void writeRevisionsXml(QDomElement &);
		void writeChainedReportsXml(QDomElement &);
		void writeConductorPlantCountersXml(QDomElement &);
		void writeDeviceTypesXml(QDomElement &);
		void writeDrawingLayersXml(QDomElement &);
		void writeTerminalLabelSplitXml(QDomElement &);
		void writeWiringRulesXml(QDomElement &);
		void writeDefinitionMarkStyleXml(QDomElement &);
		void addDiagram(Diagram *diagram, int pos = -1);
		void detachDiagram(Diagram *diagram);
		void writeBackup();
		void init();
		ProjectState openFile(QFile *file);
	public:
		static bool isContainerPath(const QString &path);
		static QString openFileFilter();
		QETResult writeCopyForOlderVersions(const QString &path);
			/// The text of the .qet writeCopyForOlderVersions() writes
		QString copyForOlderVersions();
		bool writeContainerFile(const QString &path, QString *error = nullptr);
		bool writeDatabaseFile(const QString &path, QString *error = nullptr);
		bool setKeepHistory(bool on, QString *error = nullptr);
		bool setHistoryLimit(int saves, QString *error = nullptr);
	private:
		static QUuid derivedUuid(const QByteArray &content);
		void refresh();

	// attributes
	private:
			/// When false, writeBackup() is a no-op (set by the headless CLI)
		static bool m_backup_enabled;
			/// Something changed since the last backup, see writeBackup()
		bool m_backup_needed = true;
			/// What the file this project was opened from holds beside its
			/// document: a .qetz's entries, folio parts and pictures
		QetzReader m_container;
			/// File path this project is saved to
		QString m_file_path;
			/// Current state of the project
		ProjectState m_state = Ok;
			/// Diagrams carried by the project
		QList<Diagram *> m_diagrams_list;
			/// Project title
		QString project_title_;
			/// QElectroTech version declared in the XML document at opening time
		QVersionNumber m_project_qet_version;
		bool m_newer_version_save_accepted = false;
			/// Whether options were modified
		bool m_modified = false;
			/// Whether the project is read only
		bool m_read_only = false;
		bool m_from_later_version = false;
			/// The lock sidecar of the project file (see ProjectLock)
		std::unique_ptr<ProjectLock> m_lock;
			/// File this project was opened read-only for, because another
			/// session holds its lock: write() does not write to it
		QString m_locked_out_path;
			/// Filepath for which this project is considered read only
		QString read_only_file_path_;
			/// Default dimensions and properties for new diagrams created within the project
		BorderProperties default_border_properties_ = BorderProperties::defaultProperties();
			/// Default guides for new diagrams created within the project
		QList<GuideProperties> m_default_guides;
			/// Default conductor properties for new diagrams created within the project
		ConductorProperties default_conductor_properties_ = ConductorProperties::defaultProperties();
			/// Default title block properties for new diagrams created within the project
		TitleBlockProperties default_titleblock_properties_;
			/// Default report properties
		QString m_default_report_properties = ReportProperties::defaultProperties();
			/// Default xref properties
		QHash <QString, XRefProperties> m_default_xref_properties = XRefProperties::defaultProperties();
			/// Embedded title block templates collection
		TitleBlockTemplatesProjectCollection m_titleblocks_collection;
			/// project-wide variables that will be made available to child diagrams
		DiagramContext m_project_properties;
			//scale(), moduleMm(), pxPerMm() and drawingStandard() of
			//m_project_properties, kept by refreshScaleCache() as they are
			//asked for at each paint (the standard for each folio cell)
		Scale m_scale = Scale::Px;
		DrawingStandard m_drawing_standard = DrawingStandard::AsBefore;
		qreal m_module_mm = QetUnits::defaultModuleMm;
		qreal m_px_per_mm = QetUnits::defaultPxPerMm;
		void refreshScaleCache();
		void replaceProperties(const DiagramContext &context);
			/// undo stack for this project
		QUndoStack *m_undo_stack = nullptr;
			/// True when the loaded file had element numbering schemes
			/// saved without an id (written before ids existed)
		bool m_legacy_element_autonums = false;
		void linkElementsToElementAutoNums();
		void linkElementsToElementAutoNums(Diagram *folio);
		QHash<QString, QStringList> elementAutoNumTitlesByFormula() const;
		std::optional<QUuid> elementAutoNumIdToLink(
				const DiagramContext &information,
				const QHash<QString, QStringList> &titles_by_formula,
				QHash<QUuid, QString> *title_cache = nullptr,
				QHash<QString, QUuid> *id_cache = nullptr) const;
		bool m_deferring_folios = false;
			/// readDiagramsXml() is reading the folios; and whether one read
			/// so far numbers itself with %autonum (updateDiagramsFolioData())
		bool m_reading_folios = false;
		bool m_reading_autonum_folio = false;
			/// Opening with folios built only when needed: QET_LAZY_FOLIOS
			/// is set and the database can be filled from the document
		bool m_lazy_open = false;
			/// Saving may write a folio not built as it was read
			/// (writesKeptFolios()): the file is this version's, its
			/// database rows came from it, and nothing project-wide that
			/// a folio's saved items depend on has changed since
		bool m_kept_folios_trusted = false;
			/// The file the saved date and path were set for, and the undo
			/// index then: an unchanged project keeps them (stampSaved())
		QString m_stamped_path;
		int m_stamped_undo_index = 0;
			/// The project file as this QET last read or wrote it, to see
			/// whether something else changed it since (changedOnDisk())
		QString m_disk_path;
		qint64 m_disk_size = -1;
		QDateTime m_disk_mtime;
		QFuture<QByteArray> m_disk_hash;
			/// Saving a .qetz may copy the part of a folio not built
			/// (toXml(), stage D4)
		bool m_kept_parts_trusted = false;
		bool m_kept_folios_stale = false;
			/// Something was edited since the project was opened: a table
			/// filled from the database may have changed
		bool m_edited_since_open = false;
			/// The folios buildFolioToShow() built with their partners since
			/// the last edit: it has nothing more to build for them
		QSet<Diagram *> m_folios_shown;
		void markKeptFoliosStale() {m_kept_folios_stale = true;}
			/// The file being read, for each folio's text (readDiagramsXml())
		QByteArray m_opened_content;
		bool m_auto_conductor = true;
		WireHops::Mode m_wire_hops = WireHops::Mode::None;
		ProjectOrigin::Mode m_origin = ProjectOrigin::Mode::TopLeft;
			/// Texts drawn in a turned symbol stay horizontal (on for a new
			/// project, off for one saved without it), see uprightSymbolTexts()
		bool m_upright_symbol_texts = false;
			/// The designation of a symbol placed goes to its left or
			/// above it, see designationLeftOrAbove()
		bool m_designation_left_or_above = false;
			/// Space turns a contact being placed the IEC way, see
			/// contactsIecWay()
		bool m_contacts_iec_way = false;
			/// %{plant} and %{location} give the place a symbol takes, see
			/// plantAndLocationInherited()
		bool m_plant_location_inherited = false;
			/// Wires routed automatically are saved with their path, see
			/// keepsWireShapes()
		bool m_keep_wire_shapes = false;
			/// Wires routed automatically may turn right at a terminal, see
			/// wiresTurnAtTerminals()
		bool m_wires_turn_at_terminals = false;
			/// Whether a wire someone shaped keeps its corners when one of
			/// its symbols moves, see keepsWireRoutes()
		bool m_keep_wire_routes = false;
		TextColors m_text_colors;
			/// What the label field of a symbol shows (the label only for
			/// a project saved without it), see designationDisplay()
		DesignationDisplay m_designation_display = DesignationDisplay::Label;
			/// Placing and linking follow the device types, see
			/// followDeviceTypes()
		bool m_follow_device_types = false;
			/// Contacts keep the ID of a device not drawn yet, see
			/// contactsFollowId()
		bool m_contacts_follow_id = false;
		WaitingContacts *m_waiting_contacts = nullptr;
			/// The texts in other languages, see ProjectLanguages
		ProjectLanguages m_languages;
			/// The potential types and whether conductors are drawn from them
		PotentialTypes m_potential_types;
			/// See nextPotentialType()
		QString m_next_potential_type;
		RevisionList m_revisions;
			/// The folio that last asked for the undo stack, until the
			/// event loop runs again (folioAboutToBeEdited())
		QPointer<Diagram> m_folio_being_edited;
		QSet<QString> m_open_revision_items;
		bool m_forget_folio_scheduled = false;
		void tickEditedFolios();
			/// How the definition marks of this project's conductors
			/// are drawn (definitionMarkStyle())
		DefinitionMarkStyle m_definition_mark_style;
			/// The types wires take from the sources, see derivedPotentialType()
		QHash<QUuid, QString> m_derived_potential_types;
		bool m_derived_potential_types_due = false;
		void refreshDerivedPotentialTypes();
		bool m_chained_reports = false;
		bool m_has_chained_reports_attribute = false;
			/// What pairs folio reports together, see ReportLinkKey
		ReportLinkKey m_chained_reports_key = ReportLinkKey::Label;
			/// Conductor numbering scheme -> plant -> the values its plant
			/// counters last gave there (conductorPlantCounter())
		QHash<QString, QHash<QString, QStringList>> m_conductor_plant_counters;
		DrawingLayers::Set m_drawing_layers;
			/// The project's device types, by name (deviceTypes())
		QMap<QString, DeviceType> m_device_types;
		bool m_pending_auto_link = false;
			/// Terminals draw their label split: the label ("X1") and the
			/// terminal number ("1") each in their own text field (off for
			/// a project saved without it), see terminalLabelSplit()
		bool m_terminal_label_split = false;
			/// Terminals which have no "Show name" choice of their own
			/// draw their number only (off for a project saved without
			/// it), see terminalsNumberOnly()
		bool m_terminals_number_only = false;
		WiringRules::Settings m_wiring_rules;
	bool m_terminal_strip_labels = false;
	bool m_terminal_strip_bridges = false;
	bool m_bridges_join_potential = false;
	bool m_terminals_join_by_label = false;
	bool m_terminal_sides = false;
	bool m_joined_terminals_one_circuit = false;
	bool m_potential_texts_waiting = false;
		XmlElementCollection *m_elements_collection = nullptr;
		QTimer m_save_backup_timer,
			   m_autosave_timer;
		QFuture<bool> m_backup_future;
			/// Crash-recovery snapshots, written in turn by writeBackup()
		std::array<KAutoSaveFile, BackupGenerations> m_backup_files;
			/// Why the file could not be read, see openError()
		QString m_open_error;
			/// What opening a .qetdb found and repaired, see qetdbRepair()
		QetDbFile::Repair m_qetdb_repair;
			/// What the open does with a .qetdb another program wrote to
		QetDbFile::OutsideEdit m_outside_edit = QetDbFile::OutsideEdit::Refuse;
		int m_next_backup_slot = 0;
		QUuid m_uuid = QUuid::createUuid();
		QUuid m_pending_cut;	///< see pendingCut()
		bool m_report_keys_held = false;	///< see holdReportKeys()
		QHash<QString, int> m_derived_uuid_keys;
		QSet<QUuid> m_saved_item_uuids;
			/// While opening: per uuid carried by several symbols, the copy
			/// keeping it (folio index, ordinal on that folio), see
			/// renewedSharedUuid()
		QHash<QUuid, std::pair<int, int>> m_shared_uuid_keepers;	//symbol and wire uuids the file carries, see derivedItemUuid()
		projectDataBase m_data_base;
		QVector<TerminalStrip *> m_terminal_strip_vector;
			//Called after each folio built, see setFolioBuildObserver()
		std::function<void(int, int)> m_folio_build_observer;
		QVector<Cable *> m_cables;
		QVector<Bridge *> m_bridges;
		CircuitSet m_circuits;
		QHash<QUuid, QUuid> m_circuit_items;	///< m_circuits.itemInstances()
		QSet<QString> m_circuit_symbols;	///< m_circuits.symbolsUsed()

		ProjectPropertiesHandler m_project_properties_handler;
};

Q_DECLARE_METATYPE(QETProject *)
#endif
