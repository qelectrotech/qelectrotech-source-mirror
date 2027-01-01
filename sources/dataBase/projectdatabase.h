/*
		Copyright 2006-2026 QElectroTech Team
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
#ifndef PROJECTDATABASE_H
#define PROJECTDATABASE_H

#include <functional>
#include <memory>
#include <QDateTime>
#include <QLockFile>
#include <QObject>
#include <QTimer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QPointer>
#include <QFileDialog>
#include <QHash>
#include <QMap>
#include <QDomDocument>
#include <QSet>
#include <QUuid>

#include <optional>

#include <diagramcontext.h>
#include <titleblockproperties.h>
#include <borderproperties.h>
#include <conductorproperties.h>
#include <properties/potentialtypes.h>
#include <projectcheck/openwireends.h>
#include <projectcheck/terminalbranches.h>
#include "conductorlayout.h"
#include "conductorpath.h"
#include "elementplacement.h"
#include <autoNum/assignvariables.h>
#include <autoNum/numerotationcontext.h>

class Element;
class QETProject;
class Diagram;
class Conductor;
class Terminal;
class TerminalStrip;
class QGraphicsItem;
class QDomDocument;
class BorderTitleBlock;
class DiagramContext;
class QDate;

/**
	@brief The projectDataBase class
	This class wraps a sqlite data base where you can find several things
	about the content of a project.
 *
	@note this class is still in development.
*/
class projectDataBase : public QObject
{
	Q_OBJECT

	public:
		projectDataBase(QETProject *project, QObject *parent = nullptr);
		virtual ~projectDataBase() override;

		void updateDB();
		void updateDBForce();
		void relabelRows(bool skipped_i_and_o, bool skip_i_and_o);
			//updateDB() without dataBaseUpdated(): the tables brought up
			//to date for a reader that shows nothing (a commit, a save)
		void refresh();
			/**
				The working copy (QET-SQL-FORMAT S3z2, QETDB-S3-SCOPE.md
				7.4.5): the database in a file of its own, one transaction
				open, committed after each step of the undo stack, once the
				project is open, after a save, and when anything else changed
				it (a 1 s poll). A crash leaves it as at the last commit.
				None when backups are off (the command line) and
				QET_WORKING_COPY_DIR is not set: the database is in memory.
			*/
		bool hasWorkingCopy() const {return m_working_copy;}
		static QString workingCopyDir();
			/// Start from the tables of the checked .qetdb copy @p file
			/// (S4x X2, projectdatabaseadopt.cpp)
		bool adoptFile(const QString &file, QString *error = nullptr);
		bool adopted() const {return m_adopted;}
		QSet<QUuid> foliosWithCableWires() const;
		QString stateDump() const;
		bool copyTo(const QString &file, QString *error = nullptr);
			/// The content digests (QetDbFile) of the tables the last
			/// copyTo() copied that no one wrote to since the file saved
			/// before it: a save reuses them. savedDigests() says that file
			/// was saved, with each table's (QETDB-S6-SCOPE.md §8 H5)
		QHash<QString, QByteArray> unchangedDigests() const {return m_copy_reuse;}
		void savedDigests(const QHash<QString, QByteArray> &digests);
		void openedDigests(const QHash<QString, QByteArray> &digests);
		QString workingCopyPath() const {return m_working_copy_path;}
			/// The project is open: first commit, the copy is ready
		void workingCopyOpened();
		void commitWorkingCopy();
			/// Write @p project_file from the working copy @p working_copy
			/// left by a QElectroTech that ended (--from-database)
		static bool writeWorkingCopy(const QString &working_copy, const QString &project_file,
									 QString *error = nullptr);
			/**
				updateDB() for a project just read from @p document: the
				diagram, element, terminal and conductor tables are filled
				from the document when it carries everything they need (see
				populateFromDocument()), from the built folios otherwise.
			*/
		void updateDB(const QDomDocument &document);
			/**
				Why updateDB(document) will fill the tables from the folios
				rather than from @p document, for the reasons the document
				alone can tell; empty when it knows of none. Read before the
				folios are: a project whose tables will come from the folios
				builds every folio as it opens, even with QET_LAZY_FOLIOS.
			*/
		static QString documentRefusal(const QDomDocument &document);
			/**
				Suppress the full rebuild performed by updateDB().

				While blocked, updateDB() returns immediately instead of
				repopulating every table. Meant for bulk operations -- notably
				loading a project, where each table model re-queries the
				database as it is built and would otherwise trigger one
				complete rebuild of it. The caller unblocks and calls
				updateDB() once when done; @see QETProject::readProjectXml().
			*/
		void setUpdateBlocked(bool blocked);
		QETProject *project() const;
		QSqlQuery newQuery(const QString &query = QString(), QString *error = nullptr);
		static bool isReadOnlySelect(const QString &query, QString *error = nullptr);

			/**
				The most rows any caller reads out of one query result.

				A SELECT is not bounded by how much data the project holds:
				SQLite produces rows lazily, so a query that never stops
				producing them makes the loop that reads them never stop
				either. A recursive CTE does exactly that in one line, and
				a <graphics_table>'s <query> is stored in the .qet and run
				on load -- so the text can arrive from a file rather than
				from the person at the keyboard, and opening that file is
				the whole attack.

				100000 is far above any real result: the largest table in
				the shipped examples is 396 rows. It is a backstop, not a
				page size -- a caller that hits it has almost certainly
				been handed something it should not run to completion, and
				says so rather than truncating quietly.
			*/
		static constexpr int MaxResultRows = 100000;
			/**
				The views other tools may rely on (QETDB-S10, Q1): folios,
				devices, wires and links, in engineering words.
				They keep their names and columns from one QElectroTech to
				the next; a column is only ever added. PublicViewsVersion is
				written to a .qetdb's qet_format as "views".
			*/
		static constexpr int PublicViewsVersion = 1;
		static QStringList publicViews();
		static QStringList publicViewStatements();
			/// A subquery: the plant and location the structure boxes give
			/// each element they hold (element_uuid, plant, location)
		static QString structurePlacesSql();
		QSqlDatabase database() const {return m_data_base;}
		int excludedConductorCount() const;

			//The information of every symbol placed in the project, by
			//symbol uuid: the store each symbol's information is written
			//through. A symbol not placed
			//(a preview, the symbol editor) keeps its own.
		DiagramContext elementInformation(const QUuid &element) const;
		bool hasElementInformation(const QUuid &element) const;
			//How many placed symbols hold @p element: more than one in a
			//file whose symbols were copied by an old version (F100), or
			//for a moment while a copy's uuid is renewed
		int placedElementCount(const QUuid &element) const;
			//Whether another item on the folios built has the uuid of
			//@p item, as the original of a copy not dropped yet does
		bool anotherItemHasUuidOf(QGraphicsItem *item) const;
		bool storeElementInformation(const QUuid &element, const DiagramContext &information);
		void elementInformationChanged(Element *element, const DiagramContext &information);
		void forgetElementInformation(const QUuid &element);
		void elementUuidChanged(Element *element, const QUuid &old_uuid);
			//Placed symbols whose information differs from the store's,
			//each as "uuid: why"; empty when they all agree
		QStringList elementInformationMismatches() const;

			//The kind information of every symbol placed in the project, by
			//symbol uuid (NO/NC/SW/power and the like, baked into the
			//symbol's own definition, never edited after it is built): the
			//store each symbol's kind information is written through. A
			//symbol not placed keeps its own.
		DiagramContext elementKindInformation(const QUuid &element) const;
		bool storeElementKindInformation(const QUuid &element, const DiagramContext &information);
		void forgetElementKindInformation(const QUuid &element);
			/// Where a placed symbol comes from and sits
		using ElementPlacement = ::ElementPlacement;
		bool storeElementPlacement(const QUuid &element, const ElementPlacement &placement);
		ElementPlacement elementPlacement(const QUuid &element) const;
		void forgetElementPlacement(const QUuid &element);
			/// The sequential numbers of a placed symbol or wire (their
			/// uuids don't collide, so one table holds both)
		bool storeSequence(const QUuid &item, const autonum::sequentialNumbers &numbers);
		autonum::sequentialNumbers sequence(const QUuid &item) const;
		void forgetSequence(const QUuid &item);

			//The title block properties of every folio of the project, by
			//folio uuid: the store each folio's title block is written
			//through. A folio not in a
			//project keeps its own.
		TitleBlockProperties folioTitleBlock(const QUuid &folio) const;
		const TitleBlockProperties *storedFolioTitleBlock(const QUuid &folio) const;
		Diagram *placedFolio(const QUuid &folio) const;
		void storeFolioTitleBlock(const QUuid &folio, const TitleBlockProperties &properties);
		void placeFolio(Diagram *folio);
		void folioUuidChanged(Diagram *folio, const QUuid &old_uuid);
		QStringList folioTitleBlockMismatches() const;

			//The border properties of every folio of the project, by folio
			//uuid: the store each folio's border is written through. A
			//folio not in a project keeps its own.
		const BorderProperties *storedFolioBorder(const QUuid &folio) const;
		void storeFolioBorder(const QUuid &folio, const BorderProperties &properties);

			//The folio number and total folio count of every folio of the
			//project, by folio uuid: recomputed whenever a folio is added,
			//removed or reordered (QETProject::updateDiagramsFolioData()),
			//the store each folio's number is written through.
		bool storedFolioNumber(const QUuid &folio, int *index, int *total) const;
		void storeFolioNumber(const QUuid &folio, int index, int total);

			//The project's settings (title, project properties, new-folio
			//defaults, wire hops, upright texts, split terminal labels,
			//wiring rules, chained reports, the folios' origin), one row per
			//value: @p settings is the <project> element QETProject writes
			//them into (QETProject::storeSettings()).
		struct ProjectSetting {
			QString section; int ord; QString name; QString value;
			bool operator==(const ProjectSetting &o) const {
				return section == o.section && ord == o.ord && name == o.name && value == o.value; }
		};
		void storeProjectSettings(const QDomElement &settings);
		QList<ProjectSetting> projectSettings() const {return m_project_settings;}

			//One row per value of @p element and its descendants, the
			//way the project settings and the drawn items are kept:
			//@p section is where it sits (the tag for a root), @p ord
			//which of its kind it is there.
		static void xmlRows(const QDomElement &element, const QString &section,
							int ord, QList<ProjectSetting> &rows);
		static void xmlRows(const QDomElement &element, const QString &section, int ord,
							const QString &children_section, QList<ProjectSetting> &rows);

			//The terminal strips, one row per value of what each strip's
			//toXml() writes (terminal_strip_value), by strip uuid. The strips
			//are always built, so they are written through as they change.
		void storeTerminalStrip(TerminalStrip *strip);
		void forgetTerminalStrip(const QUuid &strip);
		QList<ProjectSetting> terminalStripRows(const QUuid &strip) const {
			return m_terminal_strip_rows.value(strip);}

			//The texts of every symbol placed in the project and their
			//groups, one row per value of what the symbol saves of them
			//(its <dynamic_texts> and <texts_groups>), by symbol uuid
			//(element_text_value). A symbol not placed keeps its own.
		static QList<ProjectSetting> elementTextRowsOf(const QDomElement &element);
		bool storeElementTexts(const QUuid &element, const QList<ProjectSetting> &rows);
		QList<ProjectSetting> elementTextRows(const QUuid &element) const {
			readElementTexts(element); return m_element_texts.value(element);}
		void forgetElementTexts(const QUuid &element);
		static QList<ProjectSetting> elementValueRowsOf(const QDomElement &element);
		bool storeElementValues(const QUuid &element, const QList<ProjectSetting> &rows);
		QList<ProjectSetting> elementValueRows(const QUuid &element) const {
			return m_element_values.value(element);}
		void forgetElementValues(const QUuid &element);
			/// A folio's values (Diagram::ownValuesXml()) or the cables may
			/// have changed: written at the next read
		void queueFolioValues() {m_folio_values_changed = true;}
		void queueCables() {m_cables_changed = true;}
			/// The circuit types and instances changed: written at the next flush
		void queueCircuits() {m_circuits_changed = true;}
			/// A bridge was added, changed or removed: written at the next read
		void queueBridges() {m_bridges_changed = true;}
			//@p element's texts changed: written when the database is next
			//read (flushElementTexts())
		void queueElementTexts(Element *element);

			//The project's own symbols and title-block templates, as it
			//saves them in its <collection> and <titleblocktemplates>: each
			//symbol definition, category and template whole, one row each
			//(symbol_def, symbol_category, titleblock_template), by its path
			//in the collection or its name. Written when the database is
			//next read after queueCollections().
		void queueCollections();
		QHash<QString, QString> symbolDefinitions() const {return m_symbol_defs;}
		QHash<QString, QString> symbolCategories() const {return m_symbol_categories;}
		QHash<QString, QString> titleBlockTemplates() const {return m_titleblock_templates;}

			//The drawn items of a folio -- shapes, free texts, tables --
			//one row per value of what their toXml() writes, by item
			//uuid. @p xml is the item as saved. An item without a uuid is
			//not stored.
			//A picture's bytes are not rows: its rows carry a "#blob" row
			//with their SHA-256, and the bytes are in the blob table, once
			//however many pictures use them. @p picture is only filled
			//while the item is being stored.
		struct DrawnItem {
			QUuid folio; QString kind; QList<ProjectSetting> rows; QByteArray picture;
			int seq = 0;   ///< its place among the drawn items (storeDrawnRows())
		};
		static DrawnItem drawnItemOf(const QUuid &folio, const QDomElement &xml,
									 const QByteArray &picture = QByteArray());
		bool storeDrawingItem(const QUuid &item, const QUuid &folio, const QDomElement &xml);
		bool storeDrawnRows(const QUuid &item, const DrawnItem &drawn);
		void forgetDrawingItemRows(const QUuid &item);
		void releaseBlob(const QString &hash);
		QList<ProjectSetting> drawingItemRows(const QUuid &item) const;

			//The properties of every wire placed in the project, by wire
			//uuid: the store each wire's properties are written through
			//A wire not placed keeps its own.
		ConductorProperties conductorProperties(const QUuid &conductor) const;
		bool hasConductorProperties(const QUuid &conductor) const;
		int placedConductorCount(const QUuid &conductor) const;
		void conductorPropertiesStored(Conductor *conductor, const ConductorProperties &properties);
		void conductorUuidChanged(Conductor *conductor, const QUuid &old_uuid);
		QStringList conductorPropertiesMismatches() const;

			/// Where a wire sits and how its text was placed
		using ConductorLayout = ::ConductorLayout;
		bool storeConductorLayout(const QUuid &conductor, const ConductorLayout &layout);
		ConductorLayout conductorLayout(const QUuid &conductor) const;
		void forgetConductorLayout(const QUuid &conductor);

			/// The segments of a wire the user reshaped (none: not reshaped)
		bool storeConductorPath(const QUuid &conductor, const ConductorPath &path);
		ConductorPath conductorPath(const QUuid &conductor) const;
		void forgetConductorPath(const QUuid &conductor);
		bool storeConductorRouted(const QUuid &conductor, const ConductorRoutedPath &routed);
		ConductorRoutedPath conductorRouted(const QUuid &conductor) const;
		void forgetConductorRouted(const QUuid &conductor);
		void forgetAllConductorRouted();
		void storeWirePaths(const QList<Conductor *> &conductors);
		QStringList linkRowMismatches();
			/// A numbering scheme of the project (QETZ-DB-FIRST stage 2b)
		struct NumberingScheme {
			QString kind;   ///< conductor, element, folio or cable
			QString title;
			QUuid uuid;     ///< element schemes only
			NumerotationContext context;
		};
			/// The project's numbering: its schemes of every kind and the
			/// settings saved with them
		struct Numbering {
			QList<NumberingScheme> schemes;
			QString current_conductor;
			QString current_element;
			QString current_cable;
			bool freeze_new_conductors = false;
			bool freeze_new_elements = false;
			bool auto_break_conductors = false;
			bool live_auto_connect = false;    ///< see AutoConnect
			bool cable_x_axis_first = true;
			bool cable_ask_numbering = true;
		};
		void setNumbering(const Numbering &numbering);
		Numbering numbering() const;
		static Numbering numberingOf(const QSqlDatabase &db);
			/// The project @p db holds, written from its tables alone
			/// (projectdatabasewriter.cpp)
		static QDomDocument toDocument(const QSqlDatabase &db, bool deferred_folios = false);
		static bool readDocument(const QString &database_file, QDomDocument *document,
								 QString *error = nullptr, bool deferred_folios = false);
			/// The attribute of a folio element whose items are still in the
			/// database (S4x X3)
		static constexpr const char *deferred_content = "qetdb-deferred";
			/// The blocks of XML a project or folio holds that this QET
			/// does not know (a newer QET's, or a fork's), kept whole so
			/// that no format drops them. @p owner: project_owner or a
			/// folio's uuid.
		static constexpr const char *project_owner = "project";
		static QStringList foreignChildren(const QDomElement &parent, bool folio);
		void storeForeignBlocks(const QString &owner, const QStringList &blocks);
		QStringList foreignBlocks(const QString &owner) const;
		static QStringList foreignBlocksOf(const QSqlDatabase &db, const QString &owner);
		static void appendForeignBlocks(QDomElement &parent, const QStringList &blocks);
		void writeFolioContent(QDomElement &folio) const;
		static bool writeDocument(const QString &database_file, const QString &project_file,
								  QString *error = nullptr);
		bool writeProjectFromDatabase(const QString &project_file, QString *error = nullptr);
		QHash<QString, NumerotationContext> numberingSchemes(const QString &kind) const;
		bool hasNumberingScheme(const QString &kind, const QString &title) const;
		NumerotationContext numberingScheme(const QString &kind, const QString &title) const;
		QUuid numberingSchemeUuid(const QString &kind, const QString &title) const;
		QString numberingSchemeTitle(const QString &kind, const QUuid &uuid) const;
		void setNumberingScheme(const QString &kind, const QString &title,
								const NumerotationContext &context,
								const QUuid &uuid = QUuid());
		void removeNumberingScheme(const QString &kind, const QString &title);
		void renameNumberingScheme(const QString &kind, const QString &old_title,
								   const QString &new_title);
		QString numberingSetting(const QString &name, const QString &default_value = QString()) const;
		bool numberingFlag(const QString &name, bool default_value) const;
		void setNumberingSetting(const QString &name, const QString &value);
		void setNumberingFlag(const QString &name, bool value);
			//2b-4: a folio's own numbering counters (unit/ten/hundred-folio
			//sequentials), one row per (folio, owner, level, scheme, ord).
			//owner is "element" or "conductor"; level is "unitfolio",
			//"tenfolio" or "hundredfolio" (kept as Diagram's own strings,
			//not renamed, so the two stay comparable in logs/greps).
		QStringList folioCounterValues(const QUuid &folio_uuid, const QString &owner,
										const QString &level, const QString &title) const;
		void setFolioCounterValues(const QUuid &folio_uuid, const QString &owner,
								   const QString &level, const QString &title,
								   const QStringList &values);
		void renameFolioCounterScheme(const QString &owner, const QString &old_title,
									  const QString &new_title);
		bool savedLinks(const Element *element, QList<std::pair<QUuid, int>> *links);
			//The link rows are written (opening filled them): a symbol
			//built links from them (Element::initLink())
		bool holdsLinks() const {return m_holds_links;}
		void forgetLinks() {m_holds_links = false;}
		QList<std::pair<QUuid, int>> partnersToLink(const QUuid &element);
		QList<std::pair<QUuid, int>> linkRowsOf(const QUuid &element) const;
		QSet<QUuid> waitingPartners(const QUuid &element, const QSet<QUuid> &waiting);
		QSet<QUuid> waitingSymbols() const;
		QSet<QUuid> unbuiltSymbols() const;

			//Fill the three stores from a project's document before its
			//folios are built, then, once
			//they are, say how many of those values building agreed with.
		QHash<QString, QDomElement> embeddedDefinitions() const;
		void prefillFromDocument(const QDomDocument &document);
		void endPrefill(bool keep_unplaced = false);
			//A folio of a project opened with lazy folios is being built:
			//its rows came from the document already, so none are written
			//and the database is not marked changed
		void setBuildingFolio(bool building);
		bool isBuildingFolio() const {return m_building_folios > 0;}
			/// The folios whose items were edited since the last call
			/// (#2069: an open revision ticks them)
		QSet<QUuid> takeEditedFolios();
			/// The items edited since the last call, by uuid as
			/// QUuid::toString(): symbols, wires, shapes, texts and
			/// pictures (#2069: an open revision marks them)
		QSet<QString> takeEditedItems();
			/// The uuid of @p object as takeEditedItems() gives it, empty
			/// for an item it does not know
		static QString editedItemUuid(QObject *object);
			/// Drop what was noted and never written, as a drag called
			/// off: it is no edit of the folio
		void forgetEditedItems();
			/// @p object, an item of a folio, was edited, added or
			/// removed: an open revision ticks its folio
		void noteEditedItem(QObject *object);
		bool rowsFromDocument() const {return m_rows_from_document;}
		QString prefillReport() const;
		QSet<QUuid> foliosWithUnjoinedWires() const;
		QSet<QUuid> folioUuidsOfElements(const QSet<QUuid> &elements) const;
		QSet<QUuid> folioUuidsOfItems(const QSet<QUuid> &items) const;
		void flushDrawingItems();
		bool canEditUnbuilt(const QUuid &element) const;
		void editUnbuiltElementInformation(const QUuid &element, DiagramContext information);
		std::optional<DiagramContext> takeUnbuiltEdit(const QUuid &element);
		QSet<QUuid> foliosWithUnbuiltEdits() const;
		QHash<QUuid, DiagramContext> unbuiltEditsOnFolio(const QUuid &folio, bool *need_build = nullptr) const;
		bool setPlacedElementInformation(const QUuid &element, const DiagramContext &information);
		bool unbuiltWire(const QUuid &wire, QUuid *folio = nullptr) const;
		void editUnbuiltConductorProperties(const QUuid &wire, const ConductorProperties &properties);
		std::optional<ConductorProperties> takeUnbuiltWireEdit(const QUuid &wire);
		QHash<QUuid, ConductorProperties> unbuiltWireEditsOnFolio(const QUuid &folio) const;
		bool setPlacedConductorProperties(const QUuid &wire, const ConductorProperties &properties);
		QHash<QUuid, QString> elementTypesOnFolios(const QSet<QUuid> &folios) const;
			/// A symbol placed on a folio, as the element table has it
		struct FolioSymbol {
			QUuid uuid;
			QUuid folio;
			QString kind;       ///< ElementData::typeToString()
			QString location;   ///< its definition, ElementsLocation::path()
			autonum::sequentialNumbers sequence;
		};
		QList<FolioSymbol> symbolsOnFolios(const QList<QUuid> &folios) const;
		QList<QUuid> linkedSymbols(const QUuid &element) const;
			/// What a list of symbols to link shows of a symbol on a folio
			/// not built yet, read from qet_devices and qet_wires: its
			/// label, comment, sub kind and position, and the first wire
			/// on it (a folio report shows that wire's properties)
		struct LinkRow {
			QString label, comment, sub_kind, position;
			QString wire_number, wire_function, wire_voltage, wire_colour, wire_section;
		};
		QHash<QUuid, LinkRow> linkRows(const QList<QUuid> &elements,
									bool wires = true) const;
			/// A wire placed on a folio: its text and the kinds of the
			/// symbols at its ends (ElementData::typeToString()); its
			/// medium, as the file writes it (empty for an electrical one)
		struct FolioWire { QString text; QString kind1; QString kind2; QString medium; };
		QList<FolioWire> wiresOnFolios(const QList<QUuid> &folios) const;
		QString elementLabel(const QUuid &element) const;
		QString terminalName(const QUuid &terminal, const QUuid &element) const;
		std::optional<QSet<QUuid>> potentialWires(const QUuid &wire);
			/// Every potential of the project at once: wire -> group
			/// number, and the groups whose extent is not known
		struct PotentialGroups {
			QHash<QUuid, int> group_of;
			QSet<int> unknown;
			int count = 0;
			bool isUnknown(const QUuid &wire) const {return unknown.contains(group_of.value(wire, -1));}
		};
		PotentialGroups potentialGroups();
			/// The same from the tables of @p db alone, so a .qetdb read by
			/// itself, without opening the project, gives the project's answer
		static PotentialGroups potentialGroupsOf(const QSqlDatabase &db);
			/// The conductors of another medium than electrical (pipes...),
			/// which are no wires: from the conductor_properties table, then
			/// from the properties this database holds in memory, not
			/// written to the table yet
		QSet<QUuid> otherMediumWires() const;
			/// An SQL condition true for a wire whose medium, read in the
			/// column @p medium (as qet_wires has it), is electrical: empty,
			/// or any word TerminalData::mediumFromString() reads so. The
			/// lists of wires keep only those
		static QString electricalWireSql(const QString &medium);
			/// A potential that reaches more than one potential type
		struct PotentialMismatch {
			int potential = 0;
			QStringList types;      ///< the different types, sorted
			QList<QUuid> wires;     ///< the typed wires of the potential; all its wires when two sources disagree
		};
		QList<PotentialMismatch> potentialTypeMismatches();
			/// The wires that lead nowhere (OpenWireEnds::check()), after
			/// writing the links, texts and positions still held back
		QList<OpenWireEnds::Finding> openWireEnds();
			/// The branches between two strip terminals
			/// (TerminalBranches::check()), after the same writes
		QList<TerminalBranches::Finding> terminalBranches();
			/// The types wires take from the source terminals of placed
			/// symbols (PotentialTypes::Mode::AtSource): wire -> type, for
			/// each potential whose sources all name one type, and the
			/// potentials whose sources name more than one. Nothing for a
			/// potential whose extent is unknown. Worked out from the
			/// tables on each call, never stored.
		struct DerivedPotentialTypes {
			QHash<QUuid, QString> type_of;
			QHash<int, QStringList> conflicts;   ///< potential -> the types, sorted
		};
		DerivedPotentialTypes derivedPotentialTypes();
		static DerivedPotentialTypes derivedPotentialTypesOf(const QSqlDatabase &db,
															   const PotentialGroups &groups);
			/// The mode the project_setting rows of @p db name
		static bool bridgesJoinPotentialOf(const QSqlDatabase &db);
			/// Whether the symbols joined as one terminal are one circuit
			/// (issue #2136), from the same rows
		static bool joinedTerminalsOneCircuitOf(const QSqlDatabase &db);
		static PotentialTypes::Mode potentialModeOf(const QSqlDatabase &db);
			/// (Re)build the TEMP table potential_member and the TEMP view
			/// wire_potential_view; neither is ever saved
		void refreshPotentialMembers();
			/// The same on the tables of @p db alone. They do not write what
			/// the project still holds back (a wire's edited properties):
			/// on the project's own connection use the members above, which
			/// do. @p ok, if given, tells whether the TEMP objects could be
			/// built; false means the answer is not to be trusted.
			/// @p conflicts, if given, gets the potentials whose sources
			/// disagree (DerivedPotentialTypes::conflicts)
		static bool refreshPotentialMembersOf(QSqlDatabase db, QHash<int, QStringList> *conflicts = nullptr);
		static QList<PotentialBond> potentialBondsOf(const QSqlDatabase &db);
		static QList<PotentialMismatch> potentialTypeMismatchesOf(QSqlDatabase db, bool *ok = nullptr);
		static QVariant sequenceValue(const autonum::sequentialNumbers &sequence);
		static autonum::sequentialNumbers sequenceFromValue(const QVariant &value);

		void addElement         (Element *element);
		void removeElement      (Element *element);
		void elementInfoChanged (Element *element);
		void elementInfoChanged (QList<Element *> elements);

		void addDiagram         (Diagram *diagram);
		void removeDiagram      (Diagram *diagram);
		void diagramInfoChanged (Diagram *diagram);
		void diagramOrderChanged();

		void addConductor       (Conductor *conductor);
		void removeConductor    (Conductor *conductor);
		void updateConductor    (Conductor *conductor);

			//Shapes, independent texts and images: the folio's drawing
			//furniture. Anything else passed here is ignored.
		void addDrawingItem     (QGraphicsItem *item);
		void removeDrawingItem  (QGraphicsItem *item);
		void itemGroupChanged   (QGraphicsItem *item);

			/// The row of a shape, free text or picture is to be rewritten
		void drawingItemTouched(QObject *object);
	private slots:
		void drawingItemDestroyed(QObject *object);
	private:
			//Refresh the row after Conductor::setProperties().
		void conductorPropertiesChanged(Conductor *conductor);
			//Queue the element's folio cell for rewriting.
		void elementMoved(Element *element);

			/**
				Call @p changed at each @p signal of @p item, once however
				often the item is added. The function knows its item, and
				does not ask QObject::sender(): that searches everything
				connected to the database, every symbol, wire and drawn
				item of the project, at each signal.
			*/
		template <typename Item, typename Signal, typename Changed>
		void watch(Item *item, Signal signal, Changed changed)
		{
			disconnect(item, signal, this, nullptr);
			connect(item, signal, this, changed);
		}

	public:
		void spareTerminalsChanged();
			/**
				A folio's number changed without its place changing: the
				labels and wire texts made from a formula show it, and so
				do the copies of the label each symbol stores (@sa
				Element::refreshStoredLabel()), and the folio's own rows
				(diagram, diagram_info). Brought up to date at the next
				updateDB().
			*/
		void folioNumbersChanged();
			//The name a placed symbol gave one of its terminals, so the
			//lists read the name the drawing shows. A terminal instance
			//is only told apart by its uuid together with its element's
			//(@see Element::setTerminalLabel())
		void terminalNameChanged(const QUuid &element, const QUuid &terminal,
								 const QString &name);

	signals:
		void dataBaseUpdated();

	private:
		bool createDataBase();
		bool openWorkingCopy();
		void removeWorkingCopy();
		void endTransaction();
		void beginTransaction();
		void markCopy(QSqlQuery &query);
		void trackWrites(QSqlQuery &query);
		qint64 totalChanges() const;
			//What the save of the file copyTo() wrote may reuse, and the
			//write generation it was copied at (markCopy())
		QHash<QString, QByteArray> m_saved_digests, m_copy_reuse;
		qint64 m_copy_generation = -1;
		bool m_working_copy = false, m_working_copy_ready = false;
		bool m_adopted = false;
		void loadCaches();
		void recountBlobs();
		QString m_working_copy_path;
		std::unique_ptr<QLockFile> m_working_copy_lock;
		QTimer *m_working_copy_poll = nullptr;
		qint64 m_committed_changes = -1;
		QDateTime m_opened;
		void createElementNomenclatureView();
		void createPlcListView();
		void createSummaryView();
		void createWiringListView();
		void createDrawingItemView();
		void createPublicViews();
		void populateDiagramTable();
		void updateFolioPositions();
		void flushElementPositions();
		void flushElementTexts();
		void flushFolioValues();
		void flushCables();
		void flushBridges();
		void flushCircuits();
		void createCircuitInstancesView();
		bool storeKeyedRows(const QString &table, const QString &column,
							QHash<QUuid, QList<ProjectSetting>> &cache,
							const QUuid &key, const QList<ProjectSetting> &rows);
		void forgetKeyedRows(const QString &table, const QString &column,
							 QHash<QUuid, QList<ProjectSetting>> &cache, const QUuid &key);
		void flushCollections();
		void writeWholeRows(const QString &table, const QString &key,
							QHash<QString, QString> &stored, const QHash<QString, QString> &now,
							const QHash<QString, int> *order = nullptr);
		void populateElementTable();
		void insertFolioElementRows(Diagram *diagram);
		void populateElementInfoTable();
		void insertElementInfoRow(const QString &uuid);
		bool sharedElementUuids() const;
		void folioChanged(const QUuid &folio);
		void folioChanged(Diagram *folio);
		void elementFoliosChanged(Element *element);
		QUuid rowFolio(const QString &table, const QUuid &uuid);
		void refreshChangedFolios();
		void putRowsInFolioOrder();
		QHash<QString, std::pair<qint64, qint64>> folioRowRanges(const QUuid &folio);
		void refreshFolioTexts();
		void refreshNumberedFolioTexts();
		bool placeFolioRows(const QUuid &folio, const QHash<QString, std::pair<qint64, qint64>> &ranges);
		QStringList rebuildMismatches();
		void populateElementInfoTableFromFolios();
		void populateSpareTerminalTable();
		void populateDiagramInfoTable();
		void populateConductorTable();
		void insertFolioConductorRows(Diagram *diagram);
		void populateLinkTable();
		void flushLinks();
		void insertLinkRows(QSqlQuery &insert, Element *element, const std::function<bool(const QUuid &)> &waiting,
							const QList<std::pair<QUuid, int>> &old_rows);
		bool builtAlone(Element *element) const;
		bool linksLater(const QUuid &uuid) const;
		QList<std::pair<QUuid, int>> rowsToWrite(Element *element, const std::function<bool(const QUuid &)> &waiting,
												 const QList<std::pair<QUuid, int>> &old_rows) const;
		void populateDrawingItemTables(bool keep_rows = false);
		bool populateFromDocument(const QDomDocument &document, QString *why = nullptr);
		bool writeDrawingItem(QObject *object);
		void writeDrawnItem(QObject *object, const QUuid &uuid, Diagram *diagram);
		void forgetDrawingItem(QObject *object);
		void bindConductorValues(QSqlQuery &query, Conductor *conductor, Diagram *diagram);
		void watchConductor(Conductor *conductor);
		void insertTerminal(Terminal *terminal);
		void insertTerminal(const QString &uuid, const QString &element_uuid,
							const QString &name, const QVariant &index);
		void prepareQuery();
		static QHash<QString, QString> elementInfoToString(
				Element *elmt);
		void bindDiagramInfoValues(QSqlQuery &query, Diagram *diagram);
		static void bindDiagramInfoValues(QSqlQuery &query, const QUuid &diagram_uuid,
										  const BorderTitleBlock &border);
		static void bindDiagramInfoValues(QSqlQuery &query, const QUuid &diagram_uuid,
										  const DiagramContext &infos, const QDate &date);
		static void bindElementValues(QSqlQuery &query, Element *element, Diagram *diagram);
		static void bindElementInfoValues(QSqlQuery &query, Element *element);
		static void bindElementInfoValues(QSqlQuery &query, const QString &element_uuid,
										  const DiagramContext &informations,
										  const QString &label);

	private:
		QPointer<QETProject> m_project;
		bool m_update_blocked = false;
			//Starts true : the database is empty until the first rebuild.
			//Set by every method of this class that writes rows, cleared by
			//updateDB(). Callers reach the database from outside only through
			//newQuery(), and every such call site reads.
		bool m_content_changed = true;
			//What changed since the last update, when it is known: the
			//folios whose rows are rebuilt (refreshChangedFolios()), or
			//all of them. A change of anything else (a folio's place)
			//only sets m_content_changed: the rows are put back in folio
			//order.
		QSet<QUuid> m_changed_folios;
		bool m_rebuild_all = true;
			//The folio-by-folio tables are in folio order with spaced
			//rowids (putRowsInFolioOrder())
		bool m_rows_in_folio_order = false;
			//Per table, the last rowid of the rows in that order: the rows
			//after it were written since
		QHash<QString, qint64> m_ordered_rows;
			//A folio was added, removed or moved since the last update
		bool m_folio_places_changed = false;
			//A folio's number changed since the last update: the labels
			//and texts made from a formula show it, and so does what a
			//symbol stores of its own label
		bool m_folio_numbers_changed = false;
		QSqlDatabase m_data_base;
		QSqlQuery m_insert_elements_query,
				  m_insert_element_info_query,
				  m_remove_element_query,
				  m_remove_element_info_query,
				  m_update_element_query,
				  m_insert_diagram_query,
				  m_remove_diagram_query,
				  m_insert_diagram_info_query,
				  m_update_diagram_info_query,
				  m_diagram_order_changed,
				  m_diagram_info_order_changed,
				  m_insert_terminal_query,
				  m_update_terminal_name_query,
				  m_insert_conductor_query,
				  m_update_conductor_query,
				  m_remove_conductor_query,
				  m_cascade_remove_element_info_query,
				  m_cascade_remove_terminal_query,
				  m_cascade_remove_conductor_query,
				  m_cascade_remove_element_query,
				  m_insert_shape_query,
				  m_insert_independent_text_query,
				  m_insert_image_query,
				  m_store_remove_query,
				  m_store_insert_query,
				  m_remove_links_query,
				  m_conductor_properties_insert_query,
				  m_conductor_property_remove_query;

			//Which uuid's row each drawing item last wrote, and which item
			//wrote each row. A pasted copy is added to the folio still
			//carrying its source's uuid and renewed only afterwards, so two
			//live items can briefly share one: the row belongs to whichever
			//wrote it, and the other waits in m_dirty_drawing_items until its
			//uuid is its own. @see writeDrawingItem().
		QHash<QObject *, QUuid> m_drawing_item_row;
		QHash<QUuid, QObject *> m_drawing_row_owner;
		QSet<QObject *> m_dirty_drawing_items;
		QSet<QUuid> m_edited_folios;
		QSet<QString> m_edited_items;
			//Elements whose links changed since their link rows were last
			//written: a link is made first and its contact group set after,
			//so the rows are written when next read, as drawing items are.
		QList<QPointer<Element>> m_dirty_link_elements;
		QSqlQuery m_saved_links_query;
		bool m_holds_links = false;
			/// waitingSymbols() as it was last, for these folios not built
			/// and this count of symbols built alone on them
		mutable QList<Diagram *> m_waiting_folios;
		mutable int m_waiting_alone = 0;
		mutable QSet<QUuid> m_waiting_symbols;
			//Elements moved since their folio cell was last written: a move
			//sends xChanged and yChanged for every step of a drag, so the
			//cell is written when next read, as drawing items are.
		QList<QPointer<Element>> m_moved_elements;
			//Symbols whose texts changed since they were last written: a text
			//dragged or a group realigned sends a signal per step, and a group
			//is only written whole once it has settled.
		QList<QPointer<Element>> m_text_changed_elements;
			//The project's symbols, categories and templates changed since
			//they were last written; what is written, by path or name
		bool m_collections_changed = false;
		QHash<QString, QString> m_symbol_defs;
		QHash<QString, int> m_collection_order;   ///< flushCollections()
		int m_drawn_seq = 0;   ///< the last DrawnItem::seq given
		QHash<QString, QString> m_symbol_categories;
		QHash<QString, QString> m_titleblock_templates;
		QHash<QUuid, DiagramContext> m_element_information;
		QHash<QUuid, DiagramContext> m_element_kind_information;
		QHash<QUuid, ElementPlacement> m_element_placements;
		QHash<QUuid, autonum::sequentialNumbers> m_sequences;
			//Read from an adopted file one symbol at a time, the first time
			//it is asked for (readElementTexts()): most of the rows of a big
			//project, and most are never asked for
		mutable QHash<QUuid, QList<ProjectSetting>> m_element_texts;
		mutable QSet<QUuid> m_element_texts_read;
		mutable bool m_element_texts_lazy = false;
		void readElementTexts(const QUuid &element) const;
		void readAllElementTexts() const;
		QHash<QUuid, QList<ProjectSetting>> m_element_values;
		QHash<QUuid, QList<ProjectSetting>> m_folio_values;
		QHash<QUuid, QList<ProjectSetting>> m_cable_values;
		QHash<QUuid, QList<ProjectSetting>> m_circuit_values;
		QHash<QUuid, QList<ProjectSetting>> m_bridge_values;
		QHash<QUuid, QStringList> m_kept_items;   ///< kept_item, by folio
		QHash<QString, QStringList> m_foreign_blocks;   ///< foreign_block, by owner
		bool m_folio_values_changed = false;
		bool m_cables_changed = false;
		bool m_circuits_changed = false;
		bool m_bridges_changed = false;
			//The placed symbols holding each uuid: a paste or a folio copy
			//briefly gives a copy its original's uuid, so one uuid can have
			//two symbols until the copy's is renewed.
		QMultiHash<QUuid, QPointer<Element>> m_placed_elements;
			/// Information changed through the store for symbols on folios
			/// not built (editUnbuiltElementInformation()), with the folio
			/// each is on: building the symbol takes it (takeUnbuiltEdit())
		struct UnbuiltEdit { DiagramContext information; QUuid folio; bool had_information; };
		QHash<QUuid, UnbuiltEdit> m_unbuilt_edits;
			/// The same for wires (editUnbuiltConductorProperties())
		struct UnbuiltWireEdit { ConductorProperties properties; QUuid folio; };
		QHash<QUuid, UnbuiltWireEdit> m_unbuilt_wire_edits;
		QHash<QUuid, TitleBlockProperties> m_folio_titleblocks;
		QHash<QUuid, BorderProperties> m_folio_borders;
		QHash<QUuid, QPair<int, int>> m_folio_numbers; // index, total
		QList<ProjectSetting> m_project_settings;
		QHash<QUuid, QList<ProjectSetting>> m_terminal_strip_rows;
		QHash<QUuid, DrawnItem> m_drawn_items;
			//How many drawn items name each blob (by SHA-256)
		QHash<QString, int> m_blob_refs;
		QSet<QUuid> m_prefilled_drawn_items;
		QHash<QUuid, QPointer<Diagram>> m_placed_folios;
		QHash<QUuid, ConductorProperties> m_conductor_properties;
			//The rows of conductor_properties, to write only what changes
		QHash<QUuid, QHash<QString, QString>> m_conductor_attributes;
		QSet<QUuid> m_dirty_conductor_properties;
		QHash<QUuid, ConductorLayout> m_conductor_layouts;
		QHash<QUuid, ConductorPath> m_conductor_paths;
			/// The saved paths of wires routed automatically (conductor_routed)
		QHash<QUuid, ConductorRoutedPath> m_conductor_routed;
		int m_building_folios = 0;
		QSet<QUuid> m_folios_with_unjoined_wires;
			//The folios whose rows a rebuild keeps (keepUnbuiltFolioRows())
		QSet<Diagram *> m_kept_folios;
			//The tables' rows were filled from the document: those of a
			//folio not built yet are right (lazy folios)
		bool m_rows_from_document = false;
		void keepUnbuiltFolioRows();
		void restoreKeptRows(const QString &table, Diagram *folio, const QString &where);
		void dropKeptRows();
		void keepRemovedFolioRows(const QString &folio);
		void restoreRemovedFolioRows(Diagram *folio);
		bool m_changed_before_folio = false, m_blocked_before_folio = false,
			 m_rebuild_all_before_folio = false;
		QSet<QUuid> m_changed_folios_before_folio;
		QHash<QUuid, DiagramContext> m_prefilled_elements;
		QHash<QUuid, DiagramContext> m_prefilled_kinds;
		QHash<QUuid, ElementPlacement> m_prefilled_placements;
		QHash<QUuid, autonum::sequentialNumbers> m_prefilled_sequences;
		QHash<QUuid, QList<ProjectSetting>> m_prefilled_element_texts;
		QHash<QUuid, QList<ProjectSetting>> m_prefilled_element_values;
		QHash<QUuid, TitleBlockProperties> m_prefilled_folios;
		QHash<QUuid, ConductorProperties> m_prefilled_conductors;
		QHash<QUuid, ConductorLayout> m_prefilled_layouts;
		QHash<QUuid, ConductorPath> m_prefilled_paths;
		QHash<QUuid, ConductorRoutedPath> m_prefilled_routed;
		struct PrefillTally {
			int agree = 0, differ = 0, unplaced = 0;
			QMap<QString, int> fields;
		};
		PrefillTally m_prefill_tally[3];
		void flushConductorProperties();
		QMultiHash<QUuid, QPointer<Conductor>> m_placed_conductors;
		bool storeConductorProperties(const QUuid &conductor, const ConductorProperties &properties);
		void placeConductor(Conductor *conductor);
		void unplaceConductor(Conductor *conductor, const QUuid &uuid);
		Conductor *otherConductorHolder(const QUuid &uuid, const Conductor *conductor) const;
		void writeConductorRow(Conductor *conductor);
		void removeConductorRow(const QUuid &uuid);
		void unplaceFolio(Diagram *folio, const QUuid &uuid);
		void placeElement(Element *element);
		Element *otherHolder(const QUuid &uuid, const Element *element) const;
		void writeElementRows(Element *element);
		void queueLinks(Element *element);
		void queueLinksNaming(const QUuid &uuid);
		void removeElementRows(const QUuid &uuid, bool links = true);
		void unplaceElement(Element *element, const QUuid &uuid);

#ifdef QET_EXPORT_PROJECT_DB
	public:
		static void exportDb(projectDataBase *db,
				     QWidget *parent = nullptr,
				     const QString &caption = QString(),
				     const QString &dir = QString());
#endif
};

#endif // PROJECTDATABASE_H
