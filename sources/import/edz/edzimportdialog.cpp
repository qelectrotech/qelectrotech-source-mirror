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
#include "edzimportdialog.h"

#include "../../factory/elementpicturefactory.h"
#include "../../qetapp.h"
#include "../../qetmessagebox.h"
#include "../eplandxf/eplanimportdialog.h"
#include "../eplandxf/eplanpartimporter.h"
#include "edzarchive.h"
#include "edzpackage.h"
#include "edzpart.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDomDocument>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QProgressDialog>
#include <QPicture>
#include <QPixmap>
#include <QtMath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
	/// columns of the tree of the parts
	enum Column { Name, Manufacturer, Type, Content };
	/// the path of the .edz of a file item, the key of a part item
	constexpr int DataRole = Qt::UserRole;

	/**
		The drawing of the element file @p path, @p side pixels at most.
		The files of a preview are in no collection: the cache of the
		pictures, keyed by collection path, cannot tell them apart.
	*/
	QPixmap elementPixmap(const QString &path, int side, QString *name)
	{
		QFile file(path);
		QDomDocument doc;
		if (!file.open(QIODevice::ReadOnly) || !doc.setContent(&file))
			return QPixmap();
		const QDomElement definition = doc.documentElement();
		const QDomElement names = definition.firstChildElement(QStringLiteral("names"));
		for (QDomElement n = names.firstChildElement(); !n.isNull(); n = n.nextSiblingElement())
			if (name->isEmpty() || n.attribute(QStringLiteral("lang")) == QLatin1String("en"))
				*name = n.text();
		QPicture picture =
			ElementPictureFactory::instance()->pictureFromDefinition(definition);
		const QRect bounds = picture.boundingRect();
		if (bounds.isEmpty()) return QPixmap();
		const qreal scale = qMin(1.0, qreal(side) / qMax(bounds.width(), bounds.height()));
		QPixmap pixmap(QSize(qCeil(bounds.width() * scale) + 2,
				     qCeil(bounds.height() * scale) + 2));
		pixmap.fill(Qt::white);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
		painter.translate(1, 1);
		painter.scale(scale, scale);
		painter.translate(-bounds.topLeft());
		picture.play(&painter);
		return pixmap;
	}

	/// "2 macros, picture, 6 documents (210 MB)"
	QString content(const EdzPackagePart &part, const EdzPackage &package)
	{
		QStringList out;
		if (!part.macros.isEmpty())
			out << EdzImportDialog::tr("%n macro(s)", "", int(part.macros.size()));
		if (!part.macros_3d.isEmpty())
			out << EdzImportDialog::tr("%n 3D macro(s)", "", int(part.macros_3d.size()));
		if (!part.picture.isEmpty())
			out << EdzImportDialog::tr("picture");
		if (!part.documents.isEmpty()) {
			quint64 size = 0;
			for (const QString &d : part.documents)
				size += package.sizeOf(d);
			out << EdzImportDialog::tr("%n document(s), %1 MB (not copied)", "",
						   int(part.documents.size()))
				       .arg((size + 512 * 1024) / (1024 * 1024));
		}
		return out.join(QStringLiteral(", "));
	}
}

EdzImportDialog::EdzImportDialog(const QString &target_dir, QWidget *parent) :
	QDialog(parent),
	m_dir(target_dir)
{
	setWindowTitle(tr("Import EPLAN parts"));
	QSettings settings;

	auto *where = new QLabel(tr("Into the folder: %1")
				 .arg(QDir::toNativeSeparators(m_dir)), this);
	where->setWordWrap(true);

	// the packages and their parts
	m_tree = new QTreeWidget(this);
	m_tree->setObjectName(QStringLiteral("edz_parts"));
	m_tree->setHeaderLabels({tr("Part"), tr("Manufacturer"), tr("Type"),
				 tr("Content")});
	m_tree->setRootIsDecorated(true);
	m_tree->setToolTip(tr("Untick the parts not to import. Manufacturer and "
			      "type of a file can be edited: they name the folders "
			      "of the elements."));
	auto *add_files = new QPushButton(tr("Add files…"), this);
	auto *add_folder = new QPushButton(tr("Add a folder…"), this);
	auto *remove = new QPushButton(tr("Remove"), this);
	connect(add_files, &QPushButton::clicked, this, &EdzImportDialog::chooseFiles);
	connect(add_folder, &QPushButton::clicked, this, &EdzImportDialog::chooseFolder);
	connect(remove, &QPushButton::clicked, this, [this]() {
		for (QTreeWidgetItem *item : m_tree->selectedItems())
			if (!item->parent()) delete item;
		optionsChanged();
	});
	auto *file_buttons = new QHBoxLayout();
	file_buttons->addWidget(add_files);
	file_buttons->addWidget(add_folder);
	file_buttons->addWidget(remove);
	file_buttons->addStretch();

	// what to take out of them
	auto *what = new QGroupBox(tr("Elements to make"), this);
	auto check = [&](const QString &text, const char *key, bool on) {
		auto *box = new QCheckBox(text, what);
		box->setChecked(settings.value(QStringLiteral("edzimport/%1").arg(QLatin1String(key)),
					       on).toBool());
		connect(box, &QCheckBox::toggled, this, &EdzImportDialog::optionsChanged);
		return box;
	};
	m_schematic = check(tr("Multi-line schematic"), "schematic", true);
	m_overview = check(tr("Overview"), "overview", true);
	m_single_line = check(tr("Single-line"), "single_line", false);
	m_panel_layout = check(tr("Panel layout"), "panel_layout", true);
	m_merge = check(tr("A device split over several symbols also as one element"),
			"merge_split", false);
	m_subfolders = check(tr("Into subfolders manufacturer / category / type"),
			     "subfolders", true);
	auto *what_layout = new QVBoxLayout(what);
	for (QCheckBox *box : {m_schematic, m_overview, m_single_line, m_panel_layout,
			       m_merge, m_subfolders})
		what_layout->addWidget(box);
	m_category = new QLineEdit(settings.value(QStringLiteral("edzimport/category"),
						  QStringLiteral("General")).toString(), what);
	auto *category = new QFormLayout();
	category->addRow(tr("Category:"), m_category);
	what_layout->addLayout(category);

	// the manufacturer's own drawing and picture: each off whenever the
	// dialog opens, so that the user turns it on knowing what it does
	m_graphics = new QCheckBox(tr("Reproduce the manufacturer's drawings (macros)"), this);
	m_graphics->setObjectName(QStringLiteral("manufacturer_graphics"));
	m_graphics->setToolTip(tr("Off: generic symbols from the part data only. The "
				  "overview and the panel layout need it."));
	m_graphics_warning = new QLabel(
		tr("Warning: the manufacturer's drawings (macros) are protected "
		   "works of their owner. Reproduce them only where the terms of use of the "
		   "source allow it, and do not redistribute or publish the elements made "
		   "from them."),
		this);
	m_graphics_warning->setWordWrap(true);
	m_graphics_warning->setStyleSheet(QStringLiteral("color: #c0392b; font-weight: bold;"));
	m_graphics_warning->setObjectName(QStringLiteral("graphics_warning"));
	m_graphics->setChecked(false);
	m_graphics_warning->setVisible(false);
	connect(m_graphics, &QCheckBox::toggled, m_graphics_warning, &QLabel::setVisible);
	connect(m_graphics, &QCheckBox::toggled, this, &EdzImportDialog::optionsChanged);
	m_picture = new QCheckBox(tr("Product picture (reduced to 1024 px)"), this);
	m_picture->setObjectName(QStringLiteral("product_picture"));
	m_picture->setToolTip(tr("Also an element showing the picture of the part"));
	m_picture_warning = new QLabel(
		tr("Warning: the product picture is the manufacturer's photograph or "
		   "rendering, a protected work of its owner. Take it over only where the "
		   "terms of use of the source allow it, and do not redistribute or "
		   "publish the elements made from it."),
		this);
	m_picture_warning->setObjectName(QStringLiteral("picture_warning"));
	m_picture_warning->setWordWrap(true);
	m_picture_warning->setStyleSheet(QStringLiteral("color: #c0392b; font-weight: bold;"));
	m_picture->setChecked(false);
	m_picture_warning->setVisible(false);
	connect(m_picture, &QCheckBox::toggled, m_picture_warning, &QLabel::setVisible);
	connect(m_picture, &QCheckBox::toggled, this, &EdzImportDialog::optionsChanged);

	// the same terms, in the same words, as File > Import > Import part...
	auto *terms_label = new QLabel(EplanImportDialog::tr(
		"Manufacturer data (from the EPLAN Data Portal, a manufacturer's website "
		"or any other source) is subject to the terms of use of that source. You "
		"are responsible for complying with them. The elements imported from it "
		"must not be redistributed or published unless the source allows it. "
		"QElectroTech ships no manufacturer data."), this);
	terms_label->setObjectName(QStringLiteral("import_terms_text"));
	terms_label->setWordWrap(true);
	m_terms = new QCheckBox(EplanImportDialog::tr(
		"I have read this and take the responsibility."), this);
	m_terms->setObjectName(QStringLiteral("accept_terms"));
	connect(m_terms, &QCheckBox::toggled, this, &EdzImportDialog::updateButtons);
	m_force = new QCheckBox(tr("Also overwrite elements edited since an earlier "
				   "import"), this);

	// the elements that will be made
	m_preview = new QListWidget(this);
	m_preview->setObjectName(QStringLiteral("edz_preview"));
	m_preview->setViewMode(QListView::IconMode);
	m_preview->setIconSize(QSize(160, 160));
	m_preview->setGridSize(QSize(200, 215));
	m_preview->setToolTip(tr("Double click: the element in full size"));
	connect(m_preview, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
		QString name;
		const QPixmap pixmap = elementPixmap(item->data(DataRole).toString(), 1200, &name);
		if (pixmap.isNull()) return;
		QDialog view(this);
		view.setWindowTitle(name);
		auto *label = new QLabel(&view);
		label->setPixmap(pixmap);
		auto *scroll = new QScrollArea(&view);
		scroll->setWidget(label);
		scroll->setBackgroundRole(QPalette::Base);
		auto *layout = new QVBoxLayout(&view);
		layout->addWidget(scroll);
		view.resize(qMin(pixmap.width() + 40, 1300), qMin(pixmap.height() + 40, 900));
		view.exec();
	});
	m_preview->setResizeMode(QListView::Adjust);
	m_preview->setWordWrap(true);
	m_preview->setMovement(QListView::Static);
	m_preview_button = new QPushButton(tr("Preview"), this);
	connect(m_preview_button, &QPushButton::clicked, this, &EdzImportDialog::preview);

	auto *left = new QWidget(this);
	auto *left_layout = new QVBoxLayout(left);
	left_layout->setContentsMargins(0, 0, 0, 0);
	left_layout->addWidget(m_tree, 1);
	left_layout->addLayout(file_buttons);
	left_layout->addWidget(what);
	left_layout->addWidget(m_graphics);
	left_layout->addWidget(m_graphics_warning);
	left_layout->addWidget(m_picture);
	left_layout->addWidget(m_picture_warning);
	left_layout->addWidget(m_force);
	left_layout->addWidget(terms_label);
	left_layout->addWidget(m_terms);
	auto *right = new QWidget(this);
	auto *right_layout = new QVBoxLayout(right);
	right_layout->setContentsMargins(0, 0, 0, 0);
	right_layout->addWidget(m_preview, 1);
	right_layout->addWidget(m_preview_button, 0, Qt::AlignRight);
	auto *splitter = new QSplitter(this);
	splitter->addWidget(left);
	splitter->addWidget(right);
	splitter->setStretchFactor(1, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
	m_import = buttons->addButton(tr("Import"), QDialogButtonBox::AcceptRole);
	m_import->setDefault(true);
	connect(buttons, &QDialogButtonBox::accepted, this, &EdzImportDialog::runImport);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(m_tree, &QTreeWidget::itemChanged, this, &EdzImportDialog::optionsChanged);
	// manufacturer and type of a file name its folders
	m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
	m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
	connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
		[this](QTreeWidgetItem *item, int column) {
		if (!item->parent() && (column == Manufacturer || column == Type))
			m_tree->editItem(item, column);
	});

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(where);
	layout->addWidget(splitter, 1);
	layout->addWidget(buttons);
	resize(1100, 700);
	optionsChanged();
}

EdzImportDialog::~EdzImportDialog() = default;

/**
	Lists the parts of the .edz files @p paths, each once.
*/
void EdzImportDialog::addFiles(const QStringList &paths)
{
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const QSignalBlocker blocker(m_tree);
	QSet<QString> listed;
	for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
		listed << m_tree->topLevelItem(i)->data(Name, DataRole).toString();
	QStringList failed;
	// a folder of many files takes a while: shown, and can be stopped
	QProgressDialog progress(tr("Reading the EPLAN parts..."), tr("Cancel"), 0,
				 int(paths.size()), this);
	progress.setWindowModality(Qt::WindowModal);
	progress.setMinimumDuration(500);
	for (int n = 0; n < paths.size(); ++n) {
		const QString &path = paths.at(n);
		progress.setValue(n);
		progress.setLabelText(QFileInfo(path).fileName());
		if (progress.wasCanceled()) break;
		const QString file = QFileInfo(path).absoluteFilePath();
		if (listed.contains(file)) continue;
		listed << file;
		EdzPackage package;
		if (!package.readArchive(file) || package.parts().isEmpty()) {
			failed << QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(),
							     package.errorString());
			continue;
		}
		// the part data only: a few KB each
		QSet<QString> wanted;
		for (const EdzPackagePart &p : package.parts())
			wanted << p.part_xml << p.manufacturer_xml;
		EdzArchive archive;
		archive.extract(file, [&wanted](const QString &name) {
			return wanted.contains(name);
		}, 64 * 1024 * 1024);

		auto *file_item = new QTreeWidgetItem(m_tree);
		file_item->setText(Name, QFileInfo(file).fileName());
		file_item->setToolTip(Name, QDir::toNativeSeparators(file));
		file_item->setData(Name, DataRole, file);
		file_item->setFlags(file_item->flags() | Qt::ItemIsEditable);
		bool first = true;
		for (const EdzPackagePart &p : package.parts()) {
			EdzPart part;
			QFile xml(archive.filePath(p.part_xml));
			const bool read = xml.open(QIODevice::ReadOnly) && part.parse(xml.readAll());
			if (first) {
				QString manufacturer;
				if (!p.manufacturer_xml.isEmpty()) {
					QFile m(archive.filePath(p.manufacturer_xml));
					if (m.open(QIODevice::ReadOnly))
						manufacturer = EdzPart::manufacturerName(m.readAll());
				}
				if (manufacturer.isEmpty() && read)
					manufacturer = part.manufacturer();
				file_item->setText(Manufacturer,
						   EplanPartImporter::shortManufacturer(manufacturer));
				const QString own_type = read && !part.typeNumber().isEmpty()
					? part.typeNumber() : p.key.section(QLatin1Char('.'), 1);
				file_item->setText(Type, own_type);
				// the type of the first part: not to be given to another
				file_item->setData(Type, DataRole, own_type);
				first = false;
			}
			auto *item = new QTreeWidgetItem(file_item);
			item->setText(Name, p.key);
			item->setData(Name, DataRole, p.key);
			item->setCheckState(Name, Qt::Checked);
			item->setText(Type, read ? part.typeNumber() : QString());
			item->setText(Content, content(p, package));
			if (read) item->setToolTip(Name, EdzPart::text(part.attribute(
								  QStringLiteral("P_ARTICLE_DESCR1"))));
		}
		file_item->setExpanded(package.parts().size() > 1);
	}
	progress.setValue(int(paths.size()));
	for (int c = 0; c < m_tree->columnCount(); ++c)
		m_tree->resizeColumnToContents(c);
	QGuiApplication::restoreOverrideCursor();
	if (!failed.isEmpty())
		QET::QetMessageBox::warning(this, windowTitle(),
					    tr("These files cannot be read:\n%1")
						    .arg(failed.join(QLatin1Char('\n'))));
	optionsChanged();
}

void EdzImportDialog::chooseFiles()
{
	const QStringList paths = QFileDialog::getOpenFileNames(
		this, tr("Import EPLAN parts"), QETApp::lastFileDir(QString()),
		tr("EPLAN parts (*.edz)"));
	if (paths.isEmpty()) return;
	QETApp::rememberFileDir(paths.first());
	addFiles(paths);
}

/// every .edz of a folder and its subfolders
void EdzImportDialog::chooseFolder()
{
	const QString dir = QFileDialog::getExistingDirectory(
		this, tr("Import the EPLAN parts of a folder"), QETApp::lastFileDir(QString()));
	if (dir.isEmpty()) return;
	QStringList paths;
	QDirIterator it(dir, {QStringLiteral("*.edz")}, QDir::Files,
			QDirIterator::Subdirectories);
	while (it.hasNext()) paths << it.next();
	paths.sort();
	if (paths.isEmpty()) {
		QET::QetMessageBox::information(this, windowTitle(),
						tr("There is no .edz file in this folder."));
		return;
	}
	addFiles(paths);
}

void EdzImportDialog::optionsChanged()
{
	const bool graphics = m_graphics->isChecked();
	// these are the manufacturer's drawing alone
	m_overview->setEnabled(graphics);
	m_panel_layout->setEnabled(graphics);
	updateButtons();
	m_preview->clear();
	m_preview_dir.reset();
}

/// Import once a part is ticked and the terms are accepted
void EdzImportDialog::updateButtons()
{
	bool any = false;
	for (int i = 0; i < m_tree->topLevelItemCount() && !any; ++i) {
		const QTreeWidgetItem *file = m_tree->topLevelItem(i);
		for (int k = 0; k < file->childCount() && !any; ++k)
			any = file->child(k)->checkState(Name) == Qt::Checked;
	}
	m_import->setEnabled(any && m_terms->isChecked());
	m_preview_button->setEnabled(any);
}

/// what to take out of the file of @p file
EdzImportOptions EdzImportDialog::options(const QTreeWidgetItem *file) const
{
	EdzImportOptions o;
	const bool graphics = m_graphics->isChecked();
	o.schematic = m_schematic->isChecked();
	o.single_line = m_single_line->isChecked();
	o.overview = graphics && m_overview->isChecked();
	o.panel_layout = graphics && m_panel_layout->isChecked();
	o.product_picture = m_picture->isChecked();
	o.merge_split = m_merge->isChecked();
	o.subfolders = m_subfolders->isChecked();
	for (int k = 0; k < file->childCount(); ++k)
		if (file->child(k)->checkState(Name) == Qt::Checked)
			o.parts << file->child(k)->data(Name, DataRole).toString();
	return o;
}

/**
	Imports the ticked parts of every file into @p dir. @p report gets
	a few lines for each file, @p written the elements written.
	@return false when nothing at all could be imported
*/
bool EdzImportDialog::importAll(const QString &dir, bool force, QStringList *report,
				QStringList *written, int *kept)
{
	bool any = false;
	QString category = m_category->text().trimmed();
	if (category.isEmpty()) category = QStringLiteral("General");
	// the parts of all files, one step each: a big package takes a while
	int total = 0;
	for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
		total += int(options(m_tree->topLevelItem(i)).parts.size());
	QProgressDialog progress(tr("Importing the EPLAN parts..."), tr("Cancel"), 0, total, this);
	progress.setWindowModality(Qt::WindowModal);
	progress.setMinimumDuration(500);
	int done = 0;
	for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
		const QTreeWidgetItem *file = m_tree->topLevelItem(i);
		const EdzImportOptions o = options(file);
		if (o.parts.isEmpty()) continue;
		if (progress.wasCanceled()) {
			*report << tr("Cancelled: %1 and the files after it were not imported")
					   .arg(file->text(Name));
			break;
		}
		QString manufacturer = file->text(Manufacturer).trimmed();
		if (manufacturer.isEmpty()) manufacturer = tr("Unknown manufacturer");
		// the type is for the first part ticked: the one typed in, or that
		// part's own if the first part of the file is not ticked and the
		// type is still the one read from it
		QString type = file->text(Type).trimmed();
		const bool first_ticked = file->childCount()
			&& file->child(0)->checkState(Name) == Qt::Checked;
		if (!first_ticked && type == file->data(Type, DataRole).toString())
			type.clear();
		if (type.isEmpty() && first_ticked)
			type = QFileInfo(file->text(Name)).completeBaseName();

		EplanPartImporter importer;
		const QString file_name = file->text(Name);
		importer.setProgress([&progress, done, &file_name](int part, int, const QString &what) {
			progress.setValue(done + part);
			progress.setLabelText(QStringLiteral("%1\n%2").arg(file_name, what));
			QCoreApplication::processEvents();
			return !progress.wasCanceled();
		});
		importer.setForce(force);
		importer.setManufacturerGraphics(m_graphics->isChecked());
		const bool ok = importer.importEdz(file->data(Name, DataRole).toString(),
						   manufacturer, category, type, dir, o);
		*report << QStringLiteral("== %1").arg(file->text(Name));
		if (!ok) *report << tr("Failed: %1").arg(importer.errorString());
		*report << importer.messages();
		*written << importer.writtenPaths();
		*kept += int(importer.keptPaths().size());
		any = any || ok;
		done += int(o.parts.size());
	}
	progress.setValue(total);
	return any;
}

/// the elements the import will make, built into a temporary folder
void EdzImportDialog::preview()
{
	m_preview->clear();
	m_preview_dir.reset(new QTemporaryDir());
	if (!m_preview_dir->isValid()) return;
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	QStringList report, written;
	int kept = 0;
	importAll(m_preview_dir->path(), true, &report, &written, &kept);
	for (const QString &path : std::as_const(written)) {
		if (!path.endsWith(QLatin1String(".elmt"))) continue;
		QString name;
		const QPixmap pixmap = elementPixmap(path, 256, &name);
		if (name.isEmpty()) name = QFileInfo(path).completeBaseName();
		auto *item = new QListWidgetItem(QIcon(pixmap), name, m_preview);
		item->setData(DataRole, path);
		item->setToolTip(QDir::toNativeSeparators(
			QDir(m_preview_dir->path()).relativeFilePath(path)));
	}
	QGuiApplication::restoreOverrideCursor();
	if (written.isEmpty())
		QET::QetMessageBox::information(this, windowTitle(),
						report.join(QLatin1Char('\n')));
}

void EdzImportDialog::saveSettings() const
{
	QSettings settings;
	const QVector<QPair<const char *, QCheckBox *>> boxes {
		{"schematic", m_schematic}, {"overview", m_overview},
		{"single_line", m_single_line}, {"panel_layout", m_panel_layout},
		{"merge_split", m_merge},
		{"subfolders", m_subfolders}};
	for (const auto &b : boxes)
		settings.setValue(QStringLiteral("edzimport/%1").arg(QLatin1String(b.first)),
				  b.second->isChecked());
	settings.setValue(QStringLiteral("edzimport/category"), m_category->text().trimmed());
}

void EdzImportDialog::runImport()
{
	if (!m_terms->isChecked()) return;
	saveSettings();
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	QStringList report;
	int kept = 0;
	m_written.clear();
	const bool ok = importAll(m_dir, m_force->isChecked(), &report, &m_written, &kept);
	QGuiApplication::restoreOverrideCursor();

	QStringList head;
	head << tr("%n element(s) imported into %1", "", int(m_written.size()))
			.arg(QDir::toNativeSeparators(m_dir));
	if (kept)
		head << tr("%n element(s) edited since an earlier import kept as they are",
			   "", kept);
	head << tr("These elements are for your own projects: do not add them to the "
		   "QElectroTech collection and do not redistribute them.");
	report = head + QStringList(QString()) + report;

	// the report, which the user may want to keep
	QDialog dialog(this);
	dialog.setWindowTitle(tr("EPLAN import report"));
	auto *text = new QPlainTextEdit(report.join(QLatin1Char('\n')), &dialog);
	text->setReadOnly(true);
	text->setLineWrapMode(QPlainTextEdit::NoWrap);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	QPushButton *save = buttons->addButton(tr("Save…"), QDialogButtonBox::ActionRole);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
	connect(save, &QPushButton::clicked, &dialog, [&]() {
		const QString path = QFileDialog::getSaveFileName(
			&dialog, tr("Save the report"),
			QDir(QETApp::lastFileDir(QString())).filePath(QStringLiteral("edz-import.txt")),
			tr("Text files (*.txt)"));
		QFile f(path);
		if (!path.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Text))
			f.write(text->toPlainText().toUtf8());
	});
	auto *layout = new QVBoxLayout(&dialog);
	layout->addWidget(text);
	layout->addWidget(buttons);
	dialog.resize(800, 500);
	dialog.exec();
	if (ok) accept();
}
