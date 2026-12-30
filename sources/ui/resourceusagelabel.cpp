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
#include "dockfold.h"
#include "resourceusagelabel.h"

#include <QAction>
#include <QFile>
#include <QLocale>
#include <QSettings>
#include <QStringList>
#include <QThread>
#include <QTimer>

#if defined(Q_OS_WIN)
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
	//After windows.h, which it needs
#	include <psapi.h>
#elif defined(Q_OS_WASM)
#	include <emscripten/heap.h>
#else
#	include <sys/resource.h>
#	include <unistd.h>
#	if defined(Q_OS_MACOS)
#		include <mach/mach.h>
#		include <sys/sysctl.h>
#	endif
#endif

namespace {
	const QString setting = QStringLiteral("diagrameditor/show_resource_usage");

		/// @p text, in red when @p high
	QString figure(const QString &text, bool high)
	{
		const QString html = text.toHtmlEscaped();
		return high
			? QStringLiteral("<span style=\"color:#e53935; font-weight:bold;\">%1</span>").arg(html)
			: html;
	}
}

ResourceUsageLabel::ResourceUsageLabel(QWidget *parent) :
	QLabel(parent),
	m_action(new QAction(tr("Show the processor and memory use"), this)),
	m_timer(new QTimer(this))
{
	setObjectName(QStringLiteral("resource_usage_label"));
	setTextFormat(Qt::RichText);
#ifdef Q_OS_WASM
	setToolTip(tr("Memory reserved by QElectroTech in the browser. It never goes down until the page is reloaded. Red from 80 % of the most a page can reserve; a tablet may run out before."));
#else
	setToolTip(tr("Processor and memory used by QElectroTech. 100 % is every core kept busy. Red from 80 % of the processor, or of the memory it could have."));
#endif
	m_timer->setInterval(2000);
	connect(m_timer, &QTimer::timeout, this, &ResourceUsageLabel::refresh);

	m_action->setStatusTip(tr("Shows in the status bar the processor time and the memory QElectroTech uses"));
	m_action->setCheckable(true);
	m_action->setChecked(QSettings().value(setting, false).toBool());
	connect(m_action, &QAction::toggled, this, [this](bool on) {
		QSettings().setValue(setting, on);
		setVisible(on);
	});
}

void ResourceUsageLabel::showEvent(QShowEvent *event)
{
	QLabel::showEvent(event);
	m_last_cpu = -1;
	refresh();
	m_timer->start();
}

void ResourceUsageLabel::hideEvent(QHideEvent *event)
{
	m_timer->stop();
	QLabel::hideEvent(event);
}

void ResourceUsageLabel::refresh()
{
	QStringList parts;
	const qint64 cpu = cpuMilliseconds();
	if (cpu >= 0) {
			//A share of the time since the last refresh: none yet the first time
		const qint64 elapsed = m_last_cpu >= 0 ? m_since.elapsed() : 0;
		const int cores = qMax(1, QThread::idealThreadCount());
		const int percent = elapsed > 0
			? qBound(0, qRound(100.0 * (cpu - m_last_cpu) / (elapsed * cores)), 100)
			: 0;
		parts << figure(elapsed > 0 ? tr("CPU %1 %").arg(percent) : tr("CPU – %"),
				percent >= 80);
		m_last_cpu = cpu;
		m_since.start();
	}
	const qint64 memory = memoryBytes();
	if (memory >= 0) {
		const qint64 limit = memoryLimit();
		parts << figure(tr("RAM %1 GB").arg(QLocale().toString(memory / (1024.0 * 1024 * 1024), 'f', 2)),
				limit > 0 && memory >= limit * 0.8);
	}
	setText(parts.join(QStringLiteral("&nbsp;&nbsp;")));
}

qint64 ResourceUsageLabel::memoryBytes()
{
#if defined(Q_OS_WIN)
	PROCESS_MEMORY_COUNTERS counters;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
		return qint64(counters.WorkingSetSize);
#elif defined(Q_OS_WASM)
	return qint64(emscripten_get_heap_size());
#elif defined(Q_OS_MACOS)
		//The figure of the Activity Monitor
	task_vm_info_data_t info;
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(mach_task_self(), TASK_VM_INFO,
		      reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
		return qint64(info.phys_footprint);
#elif defined(Q_OS_LINUX)
		//Second field: the pages in memory
	QFile file(QStringLiteral("/proc/self/statm"));
	if (file.open(QIODevice::ReadOnly)) {
		bool ok = false;
		const qint64 pages = file.readAll().split(' ').value(1).toLongLong(&ok);
		if (ok)
			return pages * sysconf(_SC_PAGESIZE);
	}
#endif
	return -1;
}

qint64 ResourceUsageLabel::memoryLimit()
{
#if defined(Q_OS_WIN)
	MEMORYSTATUSEX status;
	status.dwLength = sizeof(status);
	const qint64 used = memoryBytes();
	if (used >= 0 && GlobalMemoryStatusEx(&status))
		return used + qint64(status.ullAvailPhys);
#elif defined(Q_OS_WASM)
	return qint64(emscripten_get_heap_max());
#elif defined(Q_OS_MACOS)
	quint64 total = 0;
	size_t size = sizeof(total);
	if (sysctlbyname("hw.memsize", &total, &size, nullptr, 0) == 0)
		return qint64(total);
#elif defined(Q_OS_LINUX)
	const qint64 used = memoryBytes();
	QFile file(QStringLiteral("/proc/meminfo"));
	if (used >= 0 && file.open(QIODevice::ReadOnly)) {
		const QByteArray key("MemAvailable:");
		for (const QByteArray &line : file.readAll().split('\n')) {
			if (!line.startsWith(key))
				continue;
			bool ok = false;
			const qint64 kib = line.mid(key.size()).simplified().split(' ').value(0).toLongLong(&ok);
			if (ok)
				return used + kib * 1024;
		}
	}
#endif
	return -1;
}

qint64 ResourceUsageLabel::cpuMilliseconds()
{
#if defined(Q_OS_WIN)
	FILETIME created, exited, kernel, user;
	if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
			//In units of 100 ns
		const auto ms = [](const FILETIME &t) {
			return qint64(((quint64(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000);
		};
		return ms(kernel) + ms(user);
	}
#elif !defined(Q_OS_WASM)
	rusage usage;
	if (getrusage(RUSAGE_SELF, &usage) == 0)
		return qint64(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000
			+ (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000;
#endif
	return -1;
}
