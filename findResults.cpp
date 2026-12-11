#include "stdafx.h"
#include "findResults.h"
#include "lexerStyles.h"
#include "theme.h"
#include "lang.h"
#include "shared/platform.h"
#include <algorithm>

#define MAX_LINE_LEN 512 // longer source lines are cut

enum { stText, stLineNo, stMatch, stTitle, stFile }; // styleFindResults[]

// the attributes of the styles of an editor (also of the hidden one with the styles of the results)
static void readAttrs(HWND hSci, std::array<CStyleAttr, 256>& attrs) {
	auto call = [hSci](UINT msg, WPARAM w) { return ::SendMessage(hSci, msg, w, 0); };
	auto backDef = (COLORREF)call(SCI_STYLEGETBACK, STYLE_DEFAULT);
	for( int style = 0; style < 256; style++ ) {
		CStyleAttr& a = attrs[style];
		a.fore = (COLORREF)call(SCI_STYLEGETFORE, style);
		a.back = (COLORREF)call(SCI_STYLEGETBACK, style);
		a.bBack = a.back != backDef; // else the background of the list: JS/CSS in HTML, {{...}}
		a.font = (call(SCI_STYLEGETBOLD, style) ? 1 : 0) | (call(SCI_STYLEGETITALIC, style) ? 2 : 0);
	}
}

/////////////////////////////////////////////////////////////////////
// CFindResults: the list

void CFindResults::Create(HWND hParent, const CResultsLook* pLook) {
	INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES};
	InitCommonControlsEx(&icc);
	m_pLook = pLook;
	m_hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
			WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS,
			0, 0, 0, 0, hParent, nullptr, g_hInst, nullptr);
	::SendMessage(m_hList, WM_SETFONT, (WPARAM)pLook->hFont, FALSE);
	::SendMessage(m_hList, CCM_SETUNICODEFORMAT, TRUE, 0); // LVN_GETDISPINFOW
	ListView_SetExtendedListViewStyle(m_hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
	::SendMessage(m_hList, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0); // no focus rectangle of the row
	LVCOLUMNW col{};
	col.mask = LVCF_WIDTH | LVCF_SUBITEM;
	col.cx = g_dpi.scale(40);
	col.iSubItem = 0; // the line numbers
	::SendMessage(m_hList, LVM_INSERTCOLUMNW, 0, (LPARAM)&col);
	col.iSubItem = 1; // the text: the rest of the width
	::SendMessage(m_hList, LVM_INSERTCOLUMNW, 1, (LPARAM)&col);
	SetWindowSubclass(m_hList, ListProc, 1, (DWORD_PTR)this);
	applyTheme();
}

void CFindResults::applyTheme() const {
	g_theme.applySci(m_hList); // scrollbars + no 3D border in dark mode
	COLORREF clrBack = g_theme.paneBack();
	ListView_SetBkColor(m_hList, clrBack);
	ListView_SetTextBkColor(m_hList, clrBack);
	ListView_SetTextColor(m_hList, g_theme.isDark() ? CTheme::clrText : GetSysColor(COLOR_WINDOWTEXT));
	InvalidateRect(m_hList, nullptr, TRUE);
}

void CFindResults::SetupStyles() {
	for( auto& file : m_files )
		if( file.hSci && ::IsWindow(file.hSci) )
			readAttrs(file.hSci, file.attrs);
	ListView_SetColumnWidth(m_hList, 0, lineNoWidth()); // the font of the line numbers
	fitColumns();
	InvalidateRect(m_hList, nullptr, TRUE);
}

string CFindResults::EscapeTitle(string s) {
	replaceStr(s, "\r", "\\r"); // extended mode: one line
	replaceStr(s, "\n", "\\n");
	replaceStr(s, "\t", "\\t");
	return s;
}

void CFindResults::Clear() {
	m_files.clear();
	m_results.clear();
	m_rows.clear();
	m_clickRow = -1;
	ResetShown();
	ListView_SetItemCountEx(m_hList, 0, 0);
}

void CFindResults::onSciClosed(HWND hSci) {
	for( auto& file : m_files )
		if( file.hSci == hSci )
			file.hSci = nullptr; // its styles are kept
}

void CFindResults::Fill(const string& sWhat, const string& sMatches, CSciWrapper& src, const string& sFile,
		const vector<Sci_CharacterRange>& ranges) {
	Begin();
	AddFile(src, src.hWnd(), sFile, ranges, false);

	string sTitle = EscapeTitle(src.getEncoding() == encAnsi ? a2utf(sWhat) : sWhat);
	sTitle += " - " + Format(sMatches.c_str(), m_cntMatches);
	if( !m_results.empty() )
		sTitle += ", " + Format(tr("%i lines").c_str(), (int)m_results.size());
	if( !sFile.empty() )
		sTitle += " - " + ExtractFileName(sFile);
	End(sTitle);
}

void CFindResults::Begin() {
	m_bFilling = true;
	Clear(); // nothing is drawn from the old results, while the files are opened
	m_cntMatches = m_cntFiles = 0;
	m_cntAllFiles = -1;
	m_bHeaders = false;
}

// the source line as shown, with its styles and the columns of its matches
static void copyLine(CSciWrapper& src, CFindResult& res, bool bAnsi) {
	int lineStart = src.PositionFromLine(res.line);
	string sLine = src.GetTextRange(lineStart, src.GetLineEndPosition(res.line));
	int trim = (int)min(sLine.find_first_not_of(" \t"), sLine.size()); // leading spaces aren't shown
	sLine.erase(0, trim);
	bool bCut = false;
	if( sLine.size() > MAX_LINE_LEN ) {
		size_t len = MAX_LINE_LEN;
		while( !bAnsi && len > 0 && ((unsigned char)sLine[len] & 0xC0) == 0x80 ) // don't cut a utf-8 char
			len--;
		sLine.resize(len);
		bCut = true;
	}
	int n = (int)sLine.size();
	string styles(n, '\0'); // of the bytes
	if( n ) {
		string cells(2 * n + 2, '\0'); // char, style
		Sci_TextRange tr;
		tr.chrg.cpMin = lineStart + trim;
		tr.chrg.cpMax = lineStart + trim + n;
		tr.lpstrText = &cells[0];
		src.Call(SCI_GETSTYLEDTEXT, 0, (intptr_t)&tr);
		for( int i = 0; i < n; i++ )
			styles[i] = cells[2 * i + 1];
	}

	// the pieces, where a style or a match starts or ends: converted to utf-16 one by one, so the columns are known
	auto clampN = [n](int i) { return max(0, min(i, n)); };
	vector<int> cuts = {0, n};
	for( int i = 1; i < n; i++ )
		if( styles[i] != styles[i - 1] )
			cuts.push_back(i);
	for( const auto& m : res.matches ) {
		cuts.push_back(clampN(m.offset - trim));
		cuts.push_back(clampN(m.offset - trim + m.len));
	}
	std::sort(cuts.begin(), cuts.end());
	cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
	vector<int> colOf(n + 1, 0); // byte -> char, at the cuts
	for( size_t k = 0; k + 1 < cuts.size(); k++ ) {
		int a = cuts[k], b = cuts[k + 1];
		colOf[a] = (int)res.wsText.size();
		string s = sLine.substr(a, b - a);
		wstring ws = bAnsi ? a2w(s) : utf2w(s);
		res.wsText += ws;
		res.styles.append(ws.size(), styles[a]);
	}
	colOf[n] = (int)res.wsText.size();
	for( auto& ch : res.wsText )
		if( ch < ' ' ) // tabs: one space, as in the outline
			ch = ' ';
	for( auto& m : res.matches ) {
		int a = m.offset - trim;
		if( a > n || (bCut && a >= n) )
			m.col = m.colEnd = -1;
		else {
			m.col = colOf[clampN(a)];
			m.colEnd = colOf[clampN(a + m.len)];
		}
	}
}

void CFindResults::AddFile(CSciWrapper& src, HWND hSci, const string& sFile, const vector<Sci_CharacterRange>& ranges,
		bool bHeader) {
	if( ranges.empty() )
		return;
	m_cntFiles++;
	m_cntMatches += (int)ranges.size();
	if( bHeader )
		m_bHeaders = true;
	bool bAnsi = src.getEncoding() == encAnsi; // ANSI is the only encoding, which Scintilla doesn't keep as utf-8

	int iFile = (int)m_files.size();
	m_files.emplace_back();
	CFindFile& file = m_files.back();
	file.sFile = sFile;
	file.hSci = hSci;
	file.first = (int)m_results.size();
	file.cntMatches = (int)ranges.size();
	file.bHeader = bHeader;
	file.bCollapsed = false;
	readAttrs(src.hWnd(), file.attrs);

	// group the matches by lines
	for( const auto& r : ranges ) {
		int line = src.LineFromPosition(r.cpMin);
		if( (int)m_results.size() == file.first || m_results.back().line != line )
			m_results.push_back({iFile, line});
		int lineStart = src.PositionFromLine(line);
		m_results.back().matches.push_back({(int)r.cpMin - lineStart, (int)(r.cpMax - r.cpMin), -1, -1});
	}
	file.cnt = (int)m_results.size() - file.first;

	// the lexer styles only the shown part of the editor: up to the last match
	src.ColorizeTo(src.GetLineEndPosition(m_results.back().line));
	for( int i = file.first; i < (int)m_results.size(); i++ )
		copyLine(src, m_results[i], bAnsi);
}

void CFindResults::End(const string& sTitle) {
	m_sTitle = sTitle;
	m_wsTitle = utf2w(sTitle);
	rebuildRows(true);
	ListView_SetColumnWidth(m_hList, 0, lineNoWidth());
	fitColumns();
	selectRow(0); // the title: no result is shown yet
	m_bFilling = false;
	// all the rows again: the list was empty, while the files were opened
	RedrawWindow(m_hList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
}

void CFindResults::rebuildRows(bool bNew) {
	m_rows.clear();
	m_clickRow = -1;
	m_rows.push_back({rowTitle, 0});
	for( int i = 0; i < (int)m_files.size(); i++ ) {
		const CFindFile& file = m_files[i];
		if( file.bHeader )
			m_rows.push_back({rowFile, i});
		if( !file.bHeader || !file.bCollapsed )
			for( int r = file.first; r < file.first + file.cnt; r++ )
				m_rows.push_back({rowResult, r});
	}
	// a new count from 0: the list has to compute its scroll and its visible rows again (no LVSICF_NOSCROLL)
	ListView_SetItemCountEx(m_hList, (int)m_rows.size(), bNew ? 0 : LVSICF_NOSCROLL);
	fitColumns(); // the vertical scrollbar can come or go
	InvalidateRect(m_hList, nullptr, FALSE);
}

int CFindResults::rowOf(int type, int idx) const {
	for( int i = 0; i < (int)m_rows.size(); i++ )
		if( m_rows[i].type == type && m_rows[i].idx == idx )
			return i;
	return -1;
}

int CFindResults::fileOfRow(int row) const {
	if( row < 0 || row >= (int)m_rows.size() )
		return -1;
	const CRow& r = m_rows[row];
	if( r.type == rowFile )
		return r.idx;
	if( r.type == rowResult ) {
		int iFile = m_results[r.idx].iFile;
		return m_files[iFile].bHeader ? iFile : -1;
	}
	return -1;
}

void CFindResults::selectRow(int row) {
	bool bFilling = m_bFilling;
	m_bFilling = true; // not a navigation by the user
	ListView_SetItemState(m_hList, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
	if( row >= 0 && row < (int)m_rows.size() ) {
		ListView_SetItemState(m_hList, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
		ListView_SetSelectionMark(m_hList, row);
		RECT rc{};
		::GetClientRect(m_hList, &rc);
		if( rc.bottom > 0 )
			ListView_EnsureVisible(m_hList, row, FALSE);
		else // no height yet (the results pane is not laid out): the list would scroll to a wrong origin,
			m_bEnsureVisible = true; // its repaints would draw no rows and the first row would be moved down
	}
	m_bFilling = bFilling;
}

void CFindResults::fitColumns() const {
	if( m_bFitting ) // the width changes the scrollbars: WM_SIZE again
		return;
	m_bFitting = true;
	RECT rc;
	::GetClientRect(m_hList, &rc);
	int w = max((int)(rc.right - ListView_GetColumnWidth(m_hList, 0)), g_dpi.scale(50));
	if( ListView_GetColumnWidth(m_hList, 1) != w )
		ListView_SetColumnWidth(m_hList, 1, w);
	m_bFitting = false;
}

int CFindResults::lineNoWidth() const {
	int maxLine = 1;
	for( const auto& res : m_results )
		maxLine = max(maxLine, res.line + 1);
	wstring ws(to_wstring(maxLine).size() + 1, L'9'); // + a digit of room: the current row is bold
	int w = (int)::SendMessage(m_hList, LVM_GETSTRINGWIDTHW, 0, (LPARAM)ws.c_str()) + g_dpi.scale(14);
	return max(w, g_dpi.scale(32)); // the fold glyph of the file rows
}

int CFindResults::glyphX(const RECT& r) {
	return r.left + g_dpi.scale(8);
}

int CFindResults::resultX(const RECT& r) {
	return r.left + ListView_GetColumnWidth(m_hList, 0) + g_dpi.scale(6 + 16); // pad as the list view + the indent
}

/////////////////////////////////////////////////////////////////////
// the navigation

const CFindResult* CFindResults::GetCurResult(int& iMatch) {
	iMatch = -1;
	int row = curRow();
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type != rowResult )
		return nullptr;
	const CFindResult& res = m_results[m_rows[row].idx];
	iMatch = row == m_clickRow ? max(0, min(m_clickMatch, (int)res.matches.size() - 1)) : 0;
	return &res;
}

bool CFindResults::SelectNext(bool bNext) {
	int row = curRow();
	int target; // in m_results
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type == rowTitle )
		target = bNext ? 0 : -1;
	else
	if( m_rows[row].type == rowFile )
		target = m_files[m_rows[row].idx].first - (bNext ? 0 : 1);
	else
		target = m_rows[row].idx + (bNext ? 1 : -1);
	if( target < 0 || target >= (int)m_results.size() )
		return false;
	CFindFile& file = m_files[m_results[target].iFile];
	if( file.bHeader && file.bCollapsed ) { // the result is shown: its file is expanded
		file.bCollapsed = false;
		bool bFilling = m_bFilling;
		m_bFilling = true;
		rebuildRows();
		m_bFilling = bFilling;
	}
	selectRow(rowOf(rowResult, target));
	return true;
}

bool CFindResults::isNewResult() {
	int iMatch;
	const CFindResult* pRes = GetCurResult(iMatch);
	int iRes = pRes ? (int)(pRes - m_results.data()) : -1;
	if( iRes == m_iShown && iMatch == m_iShownMatch )
		return false;
	m_iShown = iRes;
	m_iShownMatch = iMatch;
	return true;
}

/////////////////////////////////////////////////////////////////////
// the folding

void CFindResults::setCollapsed(int iFile, bool bCollapse) {
	if( iFile < 0 || iFile >= (int)m_files.size() || !m_files[iFile].bHeader || m_files[iFile].bCollapsed == bCollapse )
		return;
	m_files[iFile].bCollapsed = bCollapse;
	// the focused row is kept, or the file row of a hidden result
	int row = curRow();
	CRow key = row >= 0 && row < (int)m_rows.size() ? m_rows[row] : CRow{rowTitle, 0};
	bool bFilling = m_bFilling;
	m_bFilling = true;
	rebuildRows();
	int rowNew = rowOf(key.type, key.idx);
	if( rowNew < 0 && key.type == rowResult )
		rowNew = rowOf(rowFile, m_results[key.idx].iFile);
	selectRow(rowNew);
	m_bFilling = bFilling;
}

bool CFindResults::ToggleFoldAtCaret() {
	int row = curRow();
	if( !isFileRow(row) )
		return false;
	int iFile = m_rows[row].idx;
	setCollapsed(iFile, !m_files[iFile].bCollapsed);
	return true;
}

bool CFindResults::FoldCur(int mode) {
	int iFile = fileOfRow(curRow());
	if( iFile < 0 )
		return false;
	setCollapsed(iFile, mode == 0 ? !m_files[iFile].bCollapsed : mode == 1);
	return true;
}

int CFindResults::FoldState() const {
	int iFile = fileOfRow(curRow());
	return iFile < 0 ? -1 : m_files[iFile].bCollapsed ? 0 : 1;
}

void CFindResults::FoldAll(int mode) {
	if( !m_bHeaders || m_files.empty() )
		return;
	bool bCollapse = mode == 0 ? !m_files[0].bCollapsed : mode == 1;
	int row = curRow();
	CRow key = row >= 0 && row < (int)m_rows.size() ? m_rows[row] : CRow{rowTitle, 0};
	for( auto& file : m_files )
		file.bCollapsed = bCollapse;
	bool bFilling = m_bFilling;
	m_bFilling = true;
	rebuildRows();
	int rowNew = rowOf(key.type, key.idx);
	if( rowNew < 0 && key.type == rowResult )
		rowNew = rowOf(rowFile, m_results[key.idx].iFile);
	selectRow(rowNew);
	m_bFilling = bFilling;
}

/////////////////////////////////////////////////////////////////////
// copy

wstring CFindResults::rowText(int row) {
	if( row < 0 || row >= (int)m_rows.size() )
		return wstring();
	const CRow& r = m_rows[row];
	if( r.type == rowTitle )
		return m_wsTitle;
	if( r.type == rowFile )
		return utf2w(m_files[r.idx].sFile) + L" (" + to_wstring(m_files[r.idx].cntMatches) + L")";
	const CFindResult& res = m_results[r.idx];
	return to_wstring(res.line + 1) + L": " + res.wsText;
}

void CFindResults::Copy() {
	wstring ws;
	for( int i = ListView_GetNextItem(m_hList, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(m_hList, i, LVNI_SELECTED) )
		ws += rowText(i) + L"\r\n";
	if( ws.empty() || !::OpenClipboard(m_hList) )
		return;
	::EmptyClipboard();
	size_t size = (ws.size() + 1) * sizeof(wchar_t);
	if( HGLOBAL hData = ::GlobalAlloc(GMEM_MOVEABLE, size) ) {
		memcpy(::GlobalLock(hData), ws.c_str(), size);
		::GlobalUnlock(hData);
		if( !::SetClipboardData(CF_UNICODETEXT, hData) )
			::GlobalFree(hData);
	}
	::CloseClipboard();
}

void CFindResults::SelectAll() {
	bool bFilling = m_bFilling;
	m_bFilling = true;
	ListView_SetItemState(m_hList, -1, LVIS_SELECTED, LVIS_SELECTED);
	m_bFilling = bFilling;
}

/////////////////////////////////////////////////////////////////////
// the drawing

template<class F> void CFindResults::forRuns(HDC hDC, const CFindResult& res, int x, F f) {
	const CFindFile& file = m_files[res.iFile];
	auto matchAt = [&res](int i) {
		for( int k = 0; k < (int)res.matches.size(); k++ ) {
			const CFindMatch& m = res.matches[k];
			if( m.col >= 0 && m.col <= i && i < m.colEnd )
				return k;
		}
		return -1;
	};
	int n = (int)res.wsText.size();
	for( int i = 0; i < n; ) {
		unsigned char style = (unsigned char)res.styles[i];
		int iMatch = matchAt(i);
		int j = i + 1;
		while( j < n && (unsigned char)res.styles[j] == style && matchAt(j) == iMatch )
			j++;
		CStyleAttr a = file.attrs[style];
		if( iMatch >= 0 )
			a.font |= m_pLook->match.font;
		SelectObject(hDC, m_pLook->font(a.font));
		SIZE size{};
		GetTextExtentPoint32W(hDC, res.wsText.c_str() + i, j - i, &size);
		if( !f(res.wsText.c_str() + i, j - i, x, (int)size.cx, a, iMatch) )
			return;
		x += size.cx;
		i = j;
	}
}

int CFindResults::matchFromX(int row, int x) {
	RECT r;
	if( row < 0 || row >= (int)m_rows.size() || m_rows[row].type != rowResult
			|| !ListView_GetItemRect(m_hList, row, &r, LVIR_BOUNDS) )
		return 0;
	int best = 0;
	HDC hDC = ::GetDC(m_hList);
	HGDIOBJ hOld = SelectObject(hDC, m_pLook->hFont);
	forRuns(hDC, m_results[m_rows[row].idx], resultX(r), [&](const wchar_t*, int, int xRun, int, const CStyleAttr&, int iMatch) {
		if( xRun > x )
			return false;
		if( iMatch >= 0 )
			best = iMatch;
		return true;
	});
	SelectObject(hDC, hOld);
	::ReleaseDC(m_hList, hDC);
	return best;
}

// the selected rows: the selection color (strong with one readable text color if the list has the focus);
// the matches keep their background
void CFindResults::drawRow(HDC hDC, int row) {
	RECT r, rc;
	if( row < 0 || row >= (int)m_rows.size() || !ListView_GetItemRect(m_hList, row, &r, LVIR_BOUNDS) )
		return;
	::GetClientRect(m_hList, &rc);
	r.right = max(r.right, rc.right);
	const CResultsLook& look = *m_pLook;
	bool bFocus = ::GetFocus() == m_hList;
	bool bSel = (ListView_GetItemState(m_hList, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
	COLORREF clrPane = g_theme.paneBack();
	COLORREF clrSel = g_theme.selBack(bFocus);
	auto noColor = (COLORREF)-1;
	COLORREF foreSel = bSel && bFocus ? g_theme.selText() : noColor;
	int w0 = ListView_GetColumnWidth(m_hList, 0);
	int pad = g_dpi.scale(6); // as the list view

	int saved = SaveDC(hDC);
	IntersectClipRect(hDC, r.left, r.top, r.right, r.bottom);
	SetBkMode(hDC, OPAQUE);
	auto fill = [hDC](const RECT& rr, COLORREF clr) {
		SetBkColor(hDC, clr);
		ExtTextOutW(hDC, 0, 0, ETO_OPAQUE, &rr, nullptr, 0, nullptr);
	};
	auto text = [&](int x, const wchar_t* s, int len, int cx, COLORREF fore, COLORREF back) {
		RECT rr = {x, r.top, x + cx, r.bottom};
		SetBkColor(hDC, back);
		SetTextColor(hDC, fore);
		TEXTMETRICW tm{};
		GetTextMetricsW(hDC, &tm);
		ExtTextOutW(hDC, x, r.top + (r.bottom - r.top - tm.tmHeight) / 2, ETO_OPAQUE | ETO_CLIPPED, &rr, s, (UINT)len, nullptr);
		return x + cx;
	};
	auto plain = [&](int x, const wstring& ws, const CStyleAttr& a, COLORREF back) { // one style
		SelectObject(hDC, look.font(a.font));
		SIZE size{};
		GetTextExtentPoint32W(hDC, ws.c_str(), (int)ws.size(), &size);
		return text(x, ws.c_str(), (int)ws.size(), size.cx, foreSel != noColor ? foreSel : a.fore, back);
	};

	const CRow& rw = m_rows[row];
	if( rw.type == rowTitle ) {
		COLORREF back = bSel ? clrSel : look.title.bBack ? look.title.back : clrPane;
		fill(r, back);
		plain(r.left + w0 + pad, m_wsTitle, look.title, back); // in the text column, as the path of the file rows
	} else
	if( rw.type == rowFile ) { // the fold glyph in the column of the line numbers, the path over the text column
		const CFindFile& file = m_files[rw.idx];
		COLORREF back = bSel ? clrSel : look.file.bBack ? look.file.back : clrPane;
		fill(r, back);
		CStyleAttr aGlyph = look.lineNo;
		aGlyph.font = 0;
		plain(glyphX(r), file.bCollapsed ? L"\x25B8" : L"\x25BE", aGlyph, back); // right / down triangle
		int x = plain(r.left + w0 + pad, utf2w(file.sFile), look.file, back);
		plain(x, L" (" + to_wstring(file.cntMatches) + L")", look.lineNo, back);
	} else {
		const CFindResult& res = m_results[rw.idx];
		const CFindFile& file = m_files[res.iFile];

		// the line number: as in the editor, the current one bold
		const CStyleAttr& aNo = file.attrs[STYLE_LINENUMBER];
		RECT r0 = {r.left, r.top, r.left + w0, r.bottom};
		fill(r0, bSel ? g_theme.rowBack(aNo.back) : aNo.back);
		wstring wsNo = to_wstring(res.line + 1);
		SelectObject(hDC, look.fontBold(bSel));
		SetTextColor(hDC, aNo.fore);
		SetBkMode(hDC, TRANSPARENT);
		RECT rt = r0;
		rt.right -= pad;
		DrawTextW(hDC, wsNo.c_str(), (int)wsNo.size(), &rt, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		SetBkMode(hDC, OPAQUE);

		// the text: in the styles of its editor, the matches on the Match background
		RECT r1 = {r0.right, r.top, r.right, r.bottom};
		COLORREF back = bSel ? clrSel : clrPane;
		fill(r1, back);
		IntersectClipRect(hDC, r1.left, r1.top, r1.right, r1.bottom);
		forRuns(hDC, res, resultX(r), [&](const wchar_t* s, int len, int x, int cx, const CStyleAttr& a, int iMatch) {
			COLORREF b, f;
			if( iMatch >= 0 && look.match.bBack ) { // the colors of the editor on the Match background
				b = look.match.back;
				f = a.fore;
			} else {
				b = a.bBack && !bSel ? a.back : back;
				f = foreSel != noColor ? foreSel : a.fore;
			}
			text(x, s, len, cx, f, b);
			return x + cx < r1.right;
		});
	}
	RestoreDC(hDC, saved);
}

LRESULT CFindResults::onCustomDraw(NMLVCUSTOMDRAW* pCD) {
	switch( pCD->nmcd.dwDrawStage ) {
	case CDDS_PREPAINT:
		return CDRF_NOTIFYITEMDRAW;
	case CDDS_ITEMPREPAINT: // the whole row: the title and the file rows are over both columns
		drawRow(pCD->nmcd.hdc, (int)pCD->nmcd.dwItemSpec);
		return CDRF_SKIPDEFAULT;
	}
	return CDRF_DODEFAULT;
}

void CFindResults::onGetDispInfo(NMLVDISPINFOW* pDI) {
	LVITEMW& item = pDI->item;
	if( !(item.mask & LVIF_TEXT) || !item.pszText || item.cchTextMax <= 0 )
		return;
	item.pszText[0] = 0;
	int row = item.iItem;
	if( row < 0 || row >= (int)m_rows.size() )
		return;
	wstring ws;
	if( m_rows[row].type == rowResult ) {
		const CFindResult& res = m_results[m_rows[row].idx];
		ws = item.iSubItem == 0 ? to_wstring(res.line + 1) : res.wsText;
	} else
	if( item.iSubItem == 1 )
		ws = rowText(row);
	wcsncpy_s(item.pszText, item.cchTextMax, ws.c_str(), _TRUNCATE);
}

void CFindResults::PopupPoint(int &x, int &y) const {
	RECT r{};
	int row = curRow();
	if (row >= 0)
		ListView_GetItemRect(m_hList, row, &r, LVIR_BOUNDS);
	POINT pt = {r.left, r.bottom};
	::ClientToScreen(m_hList, &pt);
	x = pt.x;
	y = pt.y;
}

// Enter and Escape are for the parent; Left/Right fold the files;
// a click: the match under the mouse; Ctrl+click: the match is selected in the editor, the focus stays here
LRESULT CALLBACK CFindResults::ListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
	auto* p = (CFindResults*)ref;
	switch( msg ) {
	case WM_KEYDOWN:
		if( wParam == VK_UP || wParam == VK_DOWN || wParam == VK_PRIOR || wParam == VK_NEXT || wParam == VK_HOME || wParam == VK_END )
			p->m_clickRow = -1; // the keyboard: the first match of the row
		if( wParam == VK_RETURN || wParam == VK_ESCAPE ) {
			::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, wParam, 0);
			return 0;
		}
		if( wParam == VK_LEFT || wParam == VK_RIGHT ) { // a file row: collapse/expand; Left on a result: its file row
			bool bLeft = wParam == VK_LEFT;
			int row = p->curRow();
			int iFile = p->fileOfRow(row);
			if( iFile >= 0 ) {
				if( p->isFileRow(row) )
					p->setCollapsed(iFile, bLeft);
				else
				if( bLeft )
					p->selectRow(p->rowOf(rowFile, iFile));
			}
			return 0; // no horizontal scroll: the text column has the width of the list
		}
		break;
	case WM_CHAR:
		if( wParam == '\r' || wParam == VK_ESCAPE )
			return 0;
		break;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		LVHITTESTINFO hti{};
		hti.pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
		int row = ListView_HitTest(hWnd, &hti);
		if( row >= 0 && row < (int)p->m_rows.size() ) {
			RECT r;
			ListView_GetItemRect(hWnd, row, &r, LVIR_BOUNDS);
			if( p->isFileRow(row) && hti.pt.x < r.left + ListView_GetColumnWidth(hWnd, 0) ) { // the fold glyph
				::SetFocus(hWnd);
				p->selectRow(row);
				int iFile = p->m_rows[row].idx;
				p->setCollapsed(iFile, !p->m_files[iFile].bCollapsed);
				return 0;
			}
			if( p->m_rows[row].type == rowResult ) {
				p->m_clickRow = row;
				p->m_clickMatch = p->matchFromX(row, hti.pt.x);
				if( wParam & MK_CONTROL ) {
					::SetFocus(hWnd);
					p->selectRow(row);
					::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, VK_RETURN, 1);
					return 0;
				}
			}
		}
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam); // the list selects the row (and waits for a drag)
		if( msg == WM_LBUTTONDOWN ) // another match in the same row: no LVN_ITEMCHANGED
			::PostMessage(::GetParent(hWnd), WM_RESULTS_KEY, 0, 0);
		return lr;
	}
	case WM_SIZE: {
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam);
		p->fitColumns();
		if( p->m_bEnsureVisible && HIWORD(lParam) > 0 ) { // a row was selected, while the list had no height
			p->m_bEnsureVisible = false;
			int row = p->curRow();
			ListView_EnsureVisible(hWnd, row >= 0 ? row : 0, FALSE);
		}
		return lr;
	}
	case WM_SETFOCUS:
	case WM_KILLFOCUS: { // the color of the selection
		LRESULT lr = DefSubclassProc(hWnd, msg, wParam, lParam);
		InvalidateRect(hWnd, nullptr, FALSE);
		return lr;
	}
	}
	return DefSubclassProc(hWnd, msg, wParam, lParam);
}

/////////////////////////////////////////////////////////////////////
// CResultsTabs

extern int TAB_H;

void CResultsTabs::Create(HWND hParent, HFONT hFont, int id) {
	m_hParent = hParent;
	m_tabs.Create(hParent, 0, 0, 0, 0, id);
	m_tabs.SetVisible(false);
	m_look.Create(hFont);
	m_sciStyles.Create(hParent); // never shown
}

CFindResults* CResultsTabs::FromHwnd(HWND hList) const {
	if( !hList )
		return nullptr;
	for( auto& p : m_vTabs )
		if( p->hWnd() == hList )
			return p.get();
	return nullptr;
}

int CResultsTabs::IndexOf(const CFindResults* p) const {
	for( int i = 0; i < count(); i++ )
		if( m_vTabs[i].get() == p )
			return i;
	return -1;
}

// "foo" -> "foo" or "foo" (matches | lines) [files / all files], one line, not too long; cnt<0: still searching
static wstring caption(const string& s, int cnt = -1, int lines = 0, int files = 0, int allFiles = -1) {
	wstring ws = utf2w(CFindResults::EscapeTitle(s));
	if( ws.size() > 30 )
		ws = ws.substr(0, 29) + L"\x2026"; // ...
	ws = L"\"" + ws + L"\"";
	if( cnt >= 0 )
		ws += L" (" + to_wstring(cnt) + L" in " + to_wstring(lines) + L")";
	if( cnt >= 0 && allFiles >= 0 ) // in files
		ws += L" [" + to_wstring(files) + L" of " + to_wstring(allFiles) + L"]";
	return ws;
}

CFindResults& CResultsTabs::Prepare(const string& sCaption, bool bNewTab) {
	int i = m_iCur;
	if( bNewTab || i < 0 ) {
		auto p = make_unique<CFindResults>();
		p->Create(m_hParent, &m_look);
		m_vTabs.push_back(std::move(p));
		i = m_tabs.InsertItem(caption(sCaption));
	} else
		m_tabs.UpdateItem(i, caption(sCaption));
	m_vTabs[i]->m_sCaption = sCaption;
	Select(i);
	return *m_vTabs[i];
}

void CResultsTabs::UpdateCaption(const CFindResults& res) {
	int i = IndexOf(&res);
	if( i >= 0 )
		m_tabs.UpdateItem(i, caption(res.m_sCaption, res.cntMatches(), res.cntLines(), res.cntFiles(), res.m_cntAllFiles));
}

void CResultsTabs::Select(int i) {
	if( i < 0 || i >= count() )
		return;
	if( m_tabs.GetCurSel() != i )
		m_tabs.SetCurSel(i);
	if( i == m_iCur )
		return;
	if( Cur() )
		::ShowWindow(Cur()->hWnd(), SW_HIDE);
	m_iCur = i;
	Move(m_rect.left, m_rect.top, m_rect.width(), m_rect.height());
	if( m_bVisible )
		::ShowWindow(Cur()->hWnd(), SW_SHOW);
}

void CResultsTabs::Close(int i) {
	if( i < 0 || i >= count() )
		return;
	bool bFocus = hasFocus();
	m_vTabs[i]->Destroy();
	m_vTabs.erase(m_vTabs.begin() + i);
	m_tabs.DeleteItem(i);
	if( i != m_iCur ) { // another tab: the current one stays
		if( i < m_iCur )
			m_iCur--;
		m_tabs.SetCurSel(m_iCur);
		return;
	}
	m_iCur = -1;
	Select(min(i, count() - 1)); // the next one, or the last one
	if( bFocus && Cur() )
		::SetFocus(Cur()->hWnd());
}

void CResultsTabs::Reorder() {
	vector<unique_ptr<CFindResults>> v;
	CFindResults* pCur = Cur();
	for( int i = 0; i < m_tabs.GetItemCount(); i++ ) {
		int idx = (int)m_tabs.GetItemParam(i); // the index before the drag
		v.push_back(std::move(m_vTabs[idx]));
		if( v.back().get() == pCur )
			m_iCur = i;
	}
	m_vTabs.swap(v);
}

void CResultsTabs::Show(bool bShow) {
	m_bVisible = bShow;
	m_tabs.SetVisible(bShow);
	if( Cur() )
		::ShowWindow(Cur()->hWnd(), bShow ? SW_SHOW : SW_HIDE);
}

void CResultsTabs::Move(int x, int y, int w, int h) {
	m_rect = CRect(x, y, w, h, true);
	m_tabs.Move(x, y, w, TAB_H);
	if( Cur() )
		::MoveWindow(Cur()->hWnd(), x, y + TAB_H, max(w, 0), max(h - TAB_H, 0), TRUE);
}

void CResultsTabs::SetupStyles() {
	if( m_sciStyles.hWnd() ) { // the styles of the results, as Scintilla gives them (dark mode)
		SetupLexerStyles(m_sciStyles, styleFindResults);
		std::array<CStyleAttr, 256> attrs;
		readAttrs(m_sciStyles.hWnd(), attrs);
		m_look.text = attrs[stText];
		m_look.lineNo = attrs[stLineNo];
		m_look.match = attrs[stMatch];
		m_look.title = attrs[stTitle];
		m_look.file = attrs[stFile];
	}
	for( auto& p : m_vTabs )
		p->SetupStyles();
}

void CResultsTabs::applyTheme() {
	g_theme.applyCtrl(m_tabs.GetToolTips());
	SetupStyles();
	for( auto& p : m_vTabs )
		p->applyTheme();
	m_tabs.Invalidate();
}

void CResultsTabs::onSciClosed(HWND hSci) const {
	for( auto& p : m_vTabs )
		p->onSciClosed(hSci);
}