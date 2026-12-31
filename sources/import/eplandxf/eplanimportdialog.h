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
#ifndef EPLANIMPORTDIALOG_H
#define EPLANIMPORTDIALOG_H

#include <QDialog>

class AasxPackage;
class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QPushButton;

/**
	@brief Dialog of File > Import > Import part: imports manufacturer data in
	EPLAN and other formats (DXF package from the EPLAN Data Portal as ZIP
	or folder, single DXF, .edz part, DWG drawing, Asset Administration
	Shell package) into an element collection, sorted into
	manufacturer / category / type folders. By default only the technical
	data is taken over, with a generic symbol; the manufacturer's drawing
	is a separate option, off by default and shown with a warning. The kind of source is told by the file itself; a file or
	folder may also be dropped onto the dialog.
*/
class EplanImportDialog : public QDialog
{
	Q_OBJECT

	public:
		enum class Source { Package, Folder, Dxf, Edz, Dwg, Aasx };

		explicit EplanImportDialog(QWidget *parent = nullptr);

		/// asks for the file first; false when the user cancels
		bool chooseSource();
		/// asks for an unpacked package; false when the user cancels
		bool chooseFolder();
		/// takes @p path as the source; false when it is nothing to import
		bool setSource(const QString &path);
		/// the elements written by the last import
		QStringList writtenPaths() const { return m_written; }

	protected:
		void dragEnterEvent(QDragEnterEvent *event) override;
		void dropEvent(QDropEvent *event) override;

	private:
		void sourceChanged();
		void chooseEdz();
		void readEdz(const QString &path);
		void readWspak(const QString &path);
		void updateButtons();
		void showAasx(const AasxPackage &aasx);
		static QString aasxTerms();
		void runImport();
		QString targetDir();

		Source m_kind = Source::Package;
		QLineEdit *m_source = nullptr;
		QLineEdit *m_manufacturer = nullptr;
		QLineEdit *m_category = nullptr;
		QLineEdit *m_type = nullptr;
		QLineEdit *m_edz = nullptr;
		QPushButton *m_edz_button = nullptr;
		QComboBox *m_target = nullptr;
		QCheckBox *m_graphics = nullptr;	///< also the manufacturer's drawing
		QLabel *m_graphics_warning = nullptr;
		QCheckBox *m_terms = nullptr;
		QLabel *m_terms_label = nullptr;
		QString m_eplan_terms;         ///< the terms of the EPLAN sources
		QWidget *m_aasx_box = nullptr; ///< what an .aasx import takes, shown for one only
		QLabel *m_aasx_license = nullptr;
		QCheckBox *m_aasx_element = nullptr;
		QCheckBox *m_aasx_files = nullptr;
		QLabel *m_missing = nullptr;   ///< what still has to be filled in
		QPushButton *m_import = nullptr;
		QString m_other_dir;
		QStringList m_written;
};

#endif // EPLANIMPORTDIALOG_H
