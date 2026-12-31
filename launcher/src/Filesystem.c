//
// Created by droc101 on 11/14/2025.
//

#include "../include/Filesystem.h"

#ifdef _WIN32
#include <windows.h> // Needs to come before minwindef.h

#include <direct.h>
#include <errno.h>
#include <io.h>
#include <minwindef.h>
#include <pathcch.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <winerror.h>
#include <winnt.h>
#include "../include/AnsiCodes.h"
#else
#include <libgen.h>
#include <unistd.h>
#endif

char *GetDirectoryOfFile(char *fileName)
{
#ifdef _WIN32
	wchar_t *directory = malloc(sizeof(wchar_t) * MAX_PATH);
	if (!directory)
	{
		printf(ANSI_RED "bootstrap: malloc failed: %s\n" ANSI_RESET, strerror(errno));
		return NULL;
	}
	mbstowcs(directory, fileName, MAX_PATH);

	for (size_t i = 0; i < wcslen(directory); i++)
	{
		if (directory[i] == L'/')
		{
			directory[i] = L'\\';
		}
	}

	const HRESULT h = PathCchRemoveFileSpec(directory, MAX_PATH);
	if (!SUCCEEDED(h))
	{
		free(directory);
		return NULL;
	}
	char *outBuf = malloc(sizeof(char) * MAX_PATH);
	if (!outBuf)
	{
		free(directory);
		printf(ANSI_RED "bootstrap: malloc failed: %s\n" ANSI_RESET, strerror(errno));
		return NULL;
	}
	wcstombs(outBuf, directory, MAX_PATH);
	free(directory);
	return outBuf;
#else
	char *directory = dirname(fileName);
	return directory;
#endif
}

void ChangeDirectory(const char *dirName)
{
	chdir(dirName);
}
