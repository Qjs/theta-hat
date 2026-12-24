# Data format

Put your data in a CSV file: plain text with one line per row and commas between values. Any spreadsheet can save one. You can also copy cells in a spreadsheet and paste them here, or type into a new table.

The examples below belong to the model y = a*x + b, which reads x and predicts y. "Works" means the file loads and the model can use it. "Refused" means the app stops and tells you which cell or line to correct.

## Header row

The first row holds the column names. The model finds its data by these names: a column named x supplies x, and an equation for y is compared with a column named y. Capital letters matter, so Temp and temp are different names.

```csv valid
x,y
1,2.1
2,3.9
3,6.2
```

Two columns cannot share a name, and every row needs as many values as there are names.

```csv invalid
x,y
1,2.1
2,3.9,7
3,6.2
```

- Names may use letters, digits and underscores, and start with a letter. Others are adjusted, and the preview shows how: Temp (C) becomes Temp_C.
- Columns the model does not use, such as notes, are kept and ignored.
- If your file has no names, turn on "First row is data" in the preview and type them there.

## One row per observation

Each row is one observation: the conditions, then what you measured under them. If you measured several things at once, give each its own column in the same row.

```csv valid
x,temp,y
1,20,2.1
2,20,3.9
1,30,2.6
```

Do not spread repeated measurements across columns. Give each its own row, repeating the conditions.

```csv invalid
x,first try,second try
1,2.1,2.2
2,3.9,4.1
```

## Run

A run is a group of rows that belong together, such as one experiment or one batch. Add a column named run and give each group a name or number. You need it only when a parameter differs between groups, written as per_run in the model.

```csv valid
run,x,y
batch 1,0,0.9
batch 1,1,3.1
batch 2,0,1.4
batch 2,1,3.6
```

If there is a run column, every row needs a value in it.

```csv invalid
run,x,y
batch 1,0,0.9
,1,3.1
```

## Numbers

Write numbers with a decimal point, such as 0.25 or 2.5e-3. Do not add units, thousands separators or symbols to the value. Put units in the column name instead.

```csv valid
x,y
0.25,2.5e-3
0.5,4.9e-3
0.75,7.4e-3
```

```csv invalid
x,y
0.25 min,2.5
0.5 min,4.9
```

- Words such as NaN or n/a are not numbers. Leave the cell blank instead.
- A number too small to store, below about 1e-323, is refused rather than read as 0.
- Text right after a closing quote, as in "1"2, is refused.
- Values such as <10, meaning below a limit, are refused, not dropped. Decide what to do with them before you fit. A blank cell leaves the value out, which can shift the estimates if all of those left out are low or all are high.
- Weights must be greater than 0.

## Decimal commas

If your file writes 1,5 for one and a half, turn on "Decimal comma" in the preview. Such files usually have semicolons between values. The app never guesses, because 1,5 could also be two values.

```csv valid
x;y
1.5;2.5
2.5;3.4
3.5;4.6
```

With "Decimal comma" off, this one is refused:

```csv invalid
x;y
1,5;2,5
2,5;3,4
```

## Blanks

Leave a cell blank if a measurement is missing. That value is skipped, the rest of the row is still used, and the Status pane counts the skipped values.

```csv valid
x,y
1,2.1
2,
3,6.2
4,7.8
```

A condition the model needs cannot be blank. Fill it in or delete the row.

```csv invalid
x,y
1,2.1
,3.9
3,6.2
```

- Completely empty rows and columns, which spreadsheets often leave behind, are dropped.

## Limits

- 8 MB for each file
- 10,000 rows in total
- 256 columns
- 32 files at a time
- 64 fitted parameters, counting a per-run parameter once for each run

Anything larger is refused as a whole. The app never loads part of a file without telling you.

## Spreadsheets

Workbook files such as .xlsx and .ods cannot be opened directly. In your spreadsheet:

- Put the names in the first row and the data right below, without titles or merged cells.
- Choose File, then Save As or Download, and pick CSV. If there is a choice, pick CSV UTF-8.
- Open the new file here.

Only one sheet is saved at a time. You can also select the cells, names included, copy them, click an empty part of this app and paste.

## Several files

You can load several files together if they have the same columns. Without a run column, each file becomes a run named after the file. If data is already loaded, choose whether to replace it or add to it.

If two files both have a run column and use the same name, those rows count as one run.

This is what two files look like once combined:

```csv valid
run,x,y
monday,1,2.1
monday,2,3.9
tuesday,1,2.4
tuesday,2,4.3
```

## Project files

File, Save project (Ctrl+S) writes your work to one file ending in .theta. In the browser it goes to your downloads, and nothing is kept in the browser itself. Open it from the File menu or drop it on the window. It replaces the model, data and start values you have open, after asking.

A project holds:

- the model, as you typed it
- the data table
- start values and bounds
- the interval level, and the bootstrap's way of drawing, refits and seed
- the estimates and standard errors of the last fit, if it had intervals

Fits are not opened as results. Press Fit to work them out again. The app then says whether they match the ones in the file. Fits in the Compare tab and bootstrap results are not saved; the same seed gives the same bootstrap again.

The file is plain text, and you can change it in a text editor. The data are written with decimal points and commas between columns, whatever the original file used. The table no longer says which file and line a row came from, so messages count its rows instead.

If a file is damaged, incomplete or from a newer version, the app says so and your work stays as it was. A project can be up to 8 MB.
