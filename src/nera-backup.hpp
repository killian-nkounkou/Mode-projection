#pragma once

class QWidget;

/* Saving and restoring everything NERA remembers (styles, songs, list, settings). */
void neraExportSettings(QWidget *parent);
void neraImportSettings(QWidget *parent);

/* A copy of everything, once a day, in the "backups" folder; the last ten are kept. */
void neraAutoBackup();
void neraShowHelp(QWidget *parent);
