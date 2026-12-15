/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#ifndef EPLANPARTIMPORTER_H
#define EPLANPARTIMPORTER_H

#include <QCoreApplication>
#include <QDomDocument>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>

class MacroPackage;
struct MacroPackageArticle;
struct EplanSymbolData;

/**
	@brief What the import of an Asset Administration Shell package takes
	beyond the part data of its Digital Nameplate, which it always reads.
	Both are off by default: the files of a package are the manufacturer's
	documents, under the manufacturer's terms of use.
*/
struct AasxImportOptions
{
	/// build the element from an EPLAN part (.edz), DXF or DWG in the package
	bool build_element = false;
	/// copy the documents, pictures and the STEP model of the package
	bool copy_files = false;
};

/**
	@brief What the import of an EPLAN part (.edz) takes out of it. The
	defaults are what the import always took: the multi-line schematics,
	and the panel layout where manufacturer graphics are on.
*/
struct EdzImportOptions
{
	bool schematic = true;        ///< multi-line variants (MacroFuncType 1)
	bool single_line = false;     ///< single-line variants (2)
	bool overview = false;        ///< overview variants (4), with manufacturer graphics only
	bool panel_layout = true;     ///< 2D panel layout (6), with manufacturer graphics only
	bool product_picture = false; ///< an element with the product picture, with manufacturer graphics only
	bool merge_split = false;     ///< also one element with all the parts of a split device
	QStringList parts;            ///< keys of the parts to import; empty: all of them
	bool subfolders = true;       ///< into <manufacturer>/<category>/<type>; off: straight into the folder
	quint64 max_bytes = quint64(1) * 1024 * 1024 * 1024;  ///< most bytes unpacked
};

/**
	@brief Imports manufacturer data in EPLAN and other formats as QET elements.

	Two kinds of import:
	- by default only the technical data is taken over: manufacturer,
	  order and type number, description, terminals with their
	  connection descriptions and PLC channels; the symbol is a generic
	  one drawn by QElectroTech (EplanElementBuilder::genericSymbol());
	- with setManufacturerGraphics(true) the manufacturer's own drawing
	  (DXF, DWG, macro schematic, panel layout) is reproduced as well. The
	  drawings are works of the manufacturer; the user is responsible
	  for the terms of use of the source.

	Five sources:
	- an EPLAN Data Portal DXF package (MAC_<part>.zip or its unpacked
	  folder): commercialdata.csv with the part data and one DXF per
	  variant and representation; every variant becomes an element;
	- a single EPLAN DXF, e.g. a manufacturer download; a drawing with
	  black-box frames (one per part of a multi-part device) gives one
	  element per frame. Part data may come from the matching .edz;
	- an EPLAN part (.edz): a generic element from its part data and,
	  where the part carries the manufacturer's EPLAN macro, one element
	  per schematic variant and its panel layout;
	- an AutoCAD DWG drawing (importDwg()), e.g. the "Download DWG" of
	  WSCAD Universe, with the part data of its .wspak package;
	- an Asset Administration Shell package (importAasx()).
	The articles of a manufacturer's macro package (MacroPackage) are
	imported with importMacroPackage().

	Elements are written to <collection>/<manufacturer>/<category>/<type>/,
	each folder with a qet_directory file. UI-decoupled like EdzImporter.
*/
class EplanPartImporter
{
	Q_DECLARE_TR_FUNCTIONS(EplanPartImporter)

	public:
		bool importPackage(const QString &path, const QString &category,
				   const QString &collection_dir);
		bool importDxf(const QString &dxf_path, const QString &edz_path,
			       const QString &manufacturer, const QString &category,
			       const QString &type, const QString &collection_dir);
		/// an EPLAN part (.edz) as a generic element, in the same folder layout
		bool importEdz(const QString &edz_path, const QString &manufacturer,
			       const QString &category, const QString &type,
			       const QString &collection_dir);
		/// the same, with what to take out of it
		bool importEdz(const QString &edz_path, const QString &manufacturer,
			       const QString &category, const QString &type,
			       const QString &collection_dir, const EdzImportOptions &options);
		/// articles out of a manufacturer's macro package (ZIP or folder
		/// with EPLAN macros and article data), by type or order number
		/// An article whose type folder exists already is left as it is
		/// (skippedCount()), so a newer package only adds what is new.
		/// @param progress called before each article (done, total, type);
		/// returning false stops the import
		bool importMacroPackage(MacroPackage &package, const QStringList &types,
					const QString &category, const QString &collection_dir,
					const std::function<bool(int, int, const QString &)> &progress = {});
		/// the type folder of an article of a macro package in a collection
		/// (it need not exist); @p category empty: that of the package
		static QString macroPackageFolder(const MacroPackage &package, const MacroPackageArticle &article,
						  const QString &category, const QString &collection_dir);
		/// of the last importMacroPackage(): articles imported, articles
		/// left as they were, and those nothing could be built from (with the reason)
		int importedCount() const { return m_imported; }
		int skippedCount() const { return m_skipped; }
		QStringList failed() const { return m_failed; }
		/// an AutoCAD DWG drawing (e.g. WSCAD Universe "Download DWG"); part data from a .wspak
		bool importDwg(const QString &dwg_path, const QString &wspak_path,
			       const QString &manufacturer, const QString &category,
			       const QString &type, const QString &collection_dir);
		/// manufacturer, order, type and description from a WSCAD Universe package (.wspak)
		static QMap<QString, QString> wspakPartInfo(const QString &path);
		/// an Asset Administration Shell package (.aasx): the part data of its
		/// Digital Nameplate; on request (@p options) the element from its
		/// EDZ/DXF/DWG, and its STEP model and documents next to the collection
		bool importAasx(const QString &aasx_path, const QString &category,
				const QString &collection_dir,
				const AasxImportOptions &options = AasxImportOptions());
		/// "Phoenix Contact GmbH & Co. KG" -> "Phoenix Contact"
		static QString shortManufacturer(const QString &name);
		/// display name of a manufacturer ("SIE" -> "Siemens")
		static QString manufacturerName(const QString &name);

		/// part data (commercialdata.csv columns) of a package, for the dialog
		static QMap<QString, QString> packageInfo(const QString &path,
							  QString *error = nullptr,
							  const QString &macro = QString());

		/**
			An element file that already exists is overwritten only while it
			is as the import wrote it (ElementFingerprint); one edited since,
			or one without fingerprint, is kept and named in messages() and
			keptPaths(). @p force overwrites it all the same. Either way the
			uuids, names and element information of the old file stay.
		*/
		void setForce(bool force) { m_force = force; }
		/**
			Off (the default): generic symbols from the technical data only;
			drawings without terminals (overview, panel layout) are skipped.
			On: the manufacturer's drawing is reproduced.
		*/
		void setManufacturerGraphics(bool on) { m_graphics = on; }
		/**
			importEdz() calls @p progress at each part (@a part of @a parts
			of the file) and each macro of it (@a what); when it returns
			false the import stops there, cancelled: what was written
			stays, errorString() says so.
		*/
		using Progress = std::function<bool(int part, int parts, const QString &what)>;
		void setProgress(const Progress &progress) { m_progress = progress; }
		bool manufacturerGraphics() const { return m_graphics; }
		QStringList writtenPaths() const { return m_written; }
		/// existing elements left as they are (edited since their import)
		QStringList keptPaths() const { return m_kept; }
		QStringList messages() const { return m_messages; }
		QString errorString() const { return m_error; }

	private:
		enum class Stored { Written, Kept, Failed };
		Stored store(QDomDocument &doc, const QString &path, int indent = 4);
		void clear();
		bool finish();
		/// @p drawn as it is with manufacturer graphics, else the generic
		/// symbol of its terminals
		EplanSymbolData shape(const EplanSymbolData &drawn) const;

		bool m_force = false;
		bool m_graphics = false;	///< reproduce the manufacturer's drawing
		Progress m_progress;
		QStringList m_written;
		QStringList m_kept;
		QStringList m_from_macro;	///< elements with the channel table of their EPLAN macro
		/// folders of parts that are no PLC (a drive): no channel table there
		QStringList m_not_plc;
		QStringList m_messages;
		QString m_error;
		int m_imported = 0;
		int m_skipped = 0;
		QStringList m_failed;
};

#endif // EPLANPARTIMPORTER_H
