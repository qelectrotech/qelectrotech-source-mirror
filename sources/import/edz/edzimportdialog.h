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
#ifndef EDZIMPORTDIALOG_H
#define EDZIMPORTDIALOG_H

#include <QDialog>
#include <QScopedPointer>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTemporaryDir;
class QTreeWidget;
class QTreeWidgetItem;
struct EdzImportOptions;

/**
	@brief Imports EPLAN parts (.edz) into a folder of the user's
	collection, choosing what to take out of them.

	The dialog lists the parts of each package (a PLC with its expansion
	cards, a drive with its options ...), lets the user tick the parts
	and the representation types to import, shows a preview of the
	elements that will be made and writes a report of the import. Several
	files, or all .edz files of a folder, are imported in one go.
*/
class EdzImportDialog : public QDialog
{
	Q_OBJECT

	public:
		EdzImportDialog(const QString &target_dir, QWidget *parent = nullptr);
		~EdzImportDialog() override;

		void addFiles(const QStringList &paths);
		/// the elements written by the import
		QStringList writtenPaths() const { return m_written; }

	private:
		void chooseFiles();
		void chooseFolder();
		void optionsChanged();
		void updateButtons();
		void preview();
		void runImport();
		bool importAll(const QString &dir, bool force, QStringList *report,
			       QStringList *written, int *kept);
		EdzImportOptions options(const QTreeWidgetItem *file) const;
		void saveSettings() const;

		QString m_dir;
		QTreeWidget *m_tree = nullptr;
		QLineEdit *m_category = nullptr;
		QCheckBox *m_schematic = nullptr;
		QCheckBox *m_single_line = nullptr;
		QCheckBox *m_overview = nullptr;
		QCheckBox *m_panel_layout = nullptr;
		QCheckBox *m_picture = nullptr;
		QCheckBox *m_merge = nullptr;
		QCheckBox *m_subfolders = nullptr;
		QCheckBox *m_graphics = nullptr;
		QLabel *m_graphics_warning = nullptr;
		QLabel *m_picture_warning = nullptr;
		QCheckBox *m_terms = nullptr;
		QCheckBox *m_force = nullptr;
		QListWidget *m_preview = nullptr;
		QPushButton *m_preview_button = nullptr;
		QPushButton *m_import = nullptr;
		QScopedPointer<QTemporaryDir> m_preview_dir;
		QStringList m_written;
};

#endif // EDZIMPORTDIALOG_H
