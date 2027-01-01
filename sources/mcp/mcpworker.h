/*
	Copyright 2006-2027 The QElectroTech Team
	This file is part of QElectroTech.

	SPDX-License-Identifier: GPL-2.0-or-later
*/
#ifndef MCPWORKER_H
#define MCPWORKER_H

/**
	@brief The second process of the MCP server: opens the projects.

	Started by McpServer as "qelectrotech --mcp-worker", never by a user.
	Reads one JSON question per line and answers with lines that begin with
	marker, so that anything else printed is not mistaken for an answer:
	first an empty one, when it has read the question, then the answer. The
	last few projects stay open, which makes the second question about a
	project fast.
*/
namespace McpWorker
{
inline constexpr char marker[] = "@@QET-MCP@@";

int exec();
} // namespace McpWorker

#endif // MCPWORKER_H
