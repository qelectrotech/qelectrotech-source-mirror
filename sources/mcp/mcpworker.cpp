/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "mcpworker.h"

#include <qetproject.h>
#include <scripting/qetscripting.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <QThread>
#include <thread>

namespace
{
constexpr size_t kProjectsKept = 3;
constexpr auto kTimeToEnd = std::chrono::seconds(10);

/// What QElectroTech logged, for the answer
std::mutex s_messages_mutex;
QStringList s_messages;
QtMessageHandler s_next_handler = nullptr;
/// What the running script logs, kept in order with the messages
QStringList *s_script_log = nullptr;

void collectMessage(
		QtMsgType type, const QMessageLogContext &context, const QString &text)
{
	{
		std::lock_guard<std::mutex> lock(s_messages_mutex);
		// The script runs on the main thread; others may not touch its log
		if (s_script_log && QThread::currentThread() == qApp->thread())
			s_messages += std::exchange(*s_script_log, {});
		s_messages << qFormatLogMessage(type, context, text);
	}
	if (s_next_handler) s_next_handler(type, context, text);
}

QStringList takeMessages()
{
	std::lock_guard<std::mutex> lock(s_messages_mutex);
	return std::exchange(s_messages, {});
}

/**
	stdin, read on a thread of its own: when it closes, the server is gone,
	and a question still being worked on must not keep this process alive
	for ever.
*/
class Input
{
	public:
		Input()
		{
			std::thread([this] {
				std::string line;
				while (std::getline(std::cin, line)) {
					std::lock_guard<std::mutex> lock(m_mutex);
					m_lines.push_back(line);
					m_changed.notify_one();
				}
				{
					std::lock_guard<std::mutex> lock(m_mutex);
					m_closed = true;
					m_changed.notify_one();
				}
				std::this_thread::sleep_for(kTimeToEnd);
				std::_Exit(1);
			}).detach();
		}

		bool next(std::string &line)
		{
			std::unique_lock<std::mutex> lock(m_mutex);
			m_changed.wait(
					lock, [this] { return m_closed || !m_lines.empty(); });
			if (m_lines.empty()) return false;
			line = m_lines.front();
			m_lines.pop_front();
			return true;
		}

	private:
		std::mutex m_mutex;
		std::condition_variable m_changed;
		std::deque<std::string> m_lines;
		bool m_closed = false;
};

void say(const QByteArray &text)
{
	// On a line of its own, whatever was printed before it
	const QByteArray line = '\n' + QByteArray(McpWorker::marker) + text + '\n';
	fwrite(line.constData(), 1, size_t(line.size()), stdout);
	fflush(stdout);
}

struct OpenProject {
		QString path;
		QByteArray contents; ///< hash of the file it was opened from
		std::unique_ptr<QETProject> project;
		QStringList messages; ///< logged while it was opened
};

QByteArray hashOf(const QString &path)
{
	QFile file(path);
	QCryptographicHash hash(QCryptographicHash::Sha256);
	return file.open(QIODevice::ReadOnly) && hash.addData(&file) ? hash.result()
																 : QByteArray();
}

/// The project at @p path, opened unless it is and has not changed
OpenProject &open(std::list<OpenProject> &projects, const QString &path)
{
	const QString file = QFileInfo(path).absoluteFilePath();
	// Not the time and size: two saves can have the same
	const QByteArray contents = hashOf(path);
	for (auto it = projects.begin(); it != projects.end(); ++it) {
		if (it->path != file) continue;
		if (!contents.isEmpty() && it->contents == contents) {
			projects.splice(projects.end(), projects, it);
			return projects.back();
		}
		projects.erase(it);
		break;
	}
	takeMessages();
	OpenProject opened{file, contents, nullptr, {}};
	opened.project = std::make_unique<QETProject>(path);
	opened.messages = takeMessages();
	projects.push_back(std::move(opened));
	return projects.back();
}
} // namespace

namespace McpWorker
{

int exec()
{
	s_next_handler = qInstallMessageHandler(collectMessage);
	// Never destroyed: its thread may still be reading when this returns
	Input &input = *new Input;
	std::list<OpenProject> projects;

	std::string line;
	while (input.next(line)) {
		const QJsonObject question =
				QJsonDocument::fromJson(QByteArray::fromStdString(line))
						.object();
		// Received: if this process stops now, the question was the reason
		say(QByteArray());
		const QString path = question[QStringLiteral("project")].toString();
		const bool keep = question[QStringLiteral("keep")].toBool(true);
		QJsonObject answer;
		{
			takeMessages(); // logged after the last answer
			OpenProject &p = open(projects, path);
			QStringList messages = p.messages;
			if (p.project->state() != QETProject::Ok) {
				messages << QStringLiteral(
						"Failed to open project: %1 (state %2)")
									.arg(path, QString::number(int(
													   p.project->state())));
				answer[QStringLiteral("failed")] = true;
				projects.pop_back();
			} else {
				// One that failed, or is not kept, takes the place of no other
				while (keep && projects.size() > kProjectsKept)
					projects.pop_front();
				takeMessages(); // logged by that one
				QetScripting::LiveRun run;
				s_script_log = &run.log;
				QetScripting::runSource(
						question[QStringLiteral("script")].toString(),
						QStringLiteral("qet-mcp"), QStringLiteral("qet-mcp"),
						p.project.get(), nullptr, &run);
				s_script_log = nullptr;
				messages += takeMessages();
				messages += run.log;
				if (!run.error.isEmpty()) {
					messages << run.error;
					answer[QStringLiteral("failed")] = true;
				}
				answer[QStringLiteral("result")] = run.result;
			}
			answer[QStringLiteral("messages")] =
					QJsonArray::fromStringList(messages);
		}
		// A copy made for this question only, which the script has changed
		if (!keep && !projects.empty() &&
				projects.back().path == QFileInfo(path).absoluteFilePath())
			projects.pop_back();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QCoreApplication::processEvents();

		say(QJsonDocument(answer).toJson(QJsonDocument::Compact));
	}
	return 0;
}

} // namespace McpWorker
