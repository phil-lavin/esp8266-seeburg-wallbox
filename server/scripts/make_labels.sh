#!/bin/bash
#
# Generate a PDF of jukebox cards from images in the out/ directory.
# Cards are 77mm x 25mm, laid out in a 2-column grid with thin cut lines.
#

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
OUT_DIR="$PROJECT_DIR/out"
TEX_FILE="$PROJECT_DIR/labels/labels.tex"
PDF_OUTPUT="$PROJECT_DIR/labels"

# Card dimensions in mm
CARD_W=77
CARD_H=25

# Grid layout: 2 columns, 11 rows per page
COLS=2
ROWS=11
CARDS_PER_PAGE=$((COLS * ROWS))

# Centering on A4 (210 x 297 mm)
GRID_W=$((COLS * CARD_W))   # 154mm
GRID_H=$((ROWS * CARD_H))   # 275mm
MARGIN_X=$(echo "scale=1; (210 - $GRID_W) / 2" | bc)   # 28mm
MARGIN_Y=$(echo "scale=1; (297 - $GRID_H) / 2" | bc)   # 11mm

# Collect images sorted
IMAGES=($(find "$OUT_DIR" -maxdepth 1 -name '*.png' -printf '%f\n' | sort))
TOTAL=${#IMAGES[@]}

if [ "$TOTAL" -eq 0 ]; then
    echo "No PNG images found in $OUT_DIR"
    exit 1
fi

echo "Found $TOTAL card images"
PAGES=$(( (TOTAL + CARDS_PER_PAGE - 1) / CARDS_PER_PAGE ))
echo "Generating $PAGES page(s) with ${COLS}x${ROWS} grid layout"

# --- Generate LaTeX ---
cat > "$TEX_FILE" << 'HEADER'
\documentclass[a4paper]{article}
\usepackage[margin=0mm]{geometry}
\usepackage{graphicx}
\usepackage{tikz}
\usetikzlibrary{calc}
\pagestyle{empty}
\begin{document}
HEADER

IDX=0
PAGE=0

while [ $IDX -lt $TOTAL ]; do
    PAGE=$((PAGE + 1))

    if [ $PAGE -gt 1 ]; then
        printf '\\null\n\\newpage\n' >> "$TEX_FILE"
    fi

    cat >> "$TEX_FILE" << PAGESTART
\\begin{tikzpicture}[remember picture, overlay]
%% Page $PAGE
PAGESTART

    # Place card images in reading order (left-to-right, top-to-bottom)
    CARDS_THIS_PAGE=0
    for ROW in $(seq 0 $((ROWS - 1))); do
        for COL in $(seq 0 $((COLS - 1))); do
            if [ $IDX -ge $TOTAL ]; then
                break 2
            fi

            IMG="${IMAGES[$IDX]}"
            X_OFF=$(echo "$MARGIN_X + $COL * $CARD_W" | bc)
            Y_OFF=$(echo "$MARGIN_Y + $ROW * $CARD_H" | bc)

            cat >> "$TEX_FILE" << CARD
\\node[anchor=north west, inner sep=0pt, outer sep=0pt] at (\$(current page.north west) + (${X_OFF}mm,-${Y_OFF}mm)\$) {\\includegraphics[width=${CARD_W}mm,height=${CARD_H}mm,keepaspectratio=false]{./out/${IMG}}};
CARD

            IDX=$((IDX + 1))
            CARDS_THIS_PAGE=$((CARDS_THIS_PAGE + 1))
        done
    done

    # Calculate how many rows/cols were actually used on this page
    USED_ROWS=$(( (CARDS_THIS_PAGE + COLS - 1) / COLS ))
    # If last page is not full, only draw grid for used area
    if [ $CARDS_THIS_PAGE -lt $CARDS_PER_PAGE ]; then
        LAST_ROW_CARDS=$(( CARDS_THIS_PAGE - (USED_ROWS - 1) * COLS ))
        USED_COLS_LAST=$LAST_ROW_CARDS
    else
        USED_COLS_LAST=$COLS
    fi

    # Draw cut lines - horizontal lines
    for ROW in $(seq 0 $USED_ROWS); do
        Y_OFF=$(echo "$MARGIN_Y + $ROW * $CARD_H" | bc)
        # For the last partial row, we might have fewer columns
        if [ $ROW -eq $USED_ROWS ] && [ $USED_COLS_LAST -lt $COLS ]; then
            LINE_W=$(echo "$USED_COLS_LAST * $CARD_W" | bc)
        else
            LINE_W=$GRID_W
        fi
        cat >> "$TEX_FILE" << LINE
\\draw[black, line width=0.2pt] (\$(current page.north west) + (${MARGIN_X}mm,-${Y_OFF}mm)\$) -- ++(${LINE_W}mm,0);
LINE
    done

    # Draw cut lines - vertical lines
    for COL in $(seq 0 $COLS); do
        X_OFF=$(echo "$MARGIN_X + $COL * $CARD_W" | bc)
        # Full-height vertical lines for full columns
        if [ $COL -le $USED_COLS_LAST ] || [ $USED_ROWS -gt 1 ]; then
            if [ $CARDS_THIS_PAGE -ge $CARDS_PER_PAGE ] || [ $COL -le $USED_COLS_LAST ]; then
                VERT_H=$(echo "$USED_ROWS * $CARD_H" | bc)
            else
                VERT_H=$(echo "($USED_ROWS - 1) * $CARD_H" | bc)
            fi
            cat >> "$TEX_FILE" << LINE
\\draw[black, line width=0.2pt] (\$(current page.north west) + (${X_OFF}mm,-${MARGIN_Y}mm)\$) -- ++(0,-${VERT_H}mm);
LINE
        fi
    done

    echo '\end{tikzpicture}' >> "$TEX_FILE"
done

echo '\end{document}' >> "$TEX_FILE"

echo "Generated $TEX_FILE"

# --- Compile PDF (two passes needed for 'remember picture') ---
cd "$PROJECT_DIR"
pdflatex -interaction=nonstopmode -output-directory="$PDF_OUTPUT" "$TEX_FILE" > /dev/null
pdflatex -interaction=nonstopmode -output-directory="$PDF_OUTPUT" "$TEX_FILE" > /dev/null
echo ""
echo "PDF created: $PDF_OUTPUT/labels.pdf"
