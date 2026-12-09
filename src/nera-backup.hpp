#pragma once

class QWidget;

/* Saving and restoring everything NERA remembers (styles, songs, list, settings). */
void neraExportSettings(QWidget *parent);
void neraImportSettings(QWidget *parent);
void neraShowHelp(QWidget *parent);
