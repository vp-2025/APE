#pragma once

#include <windows.h>

// the font of a list/tree and its bold, italic, bold italic variants: the text is drawn by the styles of an editor
// (the find results, the outline, the table); f: bold | italic<<1, as the styles keep it
class CStyleFonts {
	HFONT m_hFonts[4]{}; // [bold | italic<<1]; [0] is not used: hFont
public:
	HFONT hFont{};     // the base font (f 0): not owned

	CStyleFonts() = default;
	CStyleFonts(const CStyleFonts&) = delete;
	CStyleFonts& operator=(const CStyleFonts&) = delete;
	~CStyleFonts() { for (auto &h: m_hFonts) if (h) ::DeleteObject(h); }

	// hFontBase nullptr: DEFAULT_GUI_FONT
	void Create(HFONT hFontBase) {
		hFont = hFontBase ? hFontBase : (HFONT)::GetStockObject(DEFAULT_GUI_FONT);
		LOGFONT lf{};
		if( !::GetObject(hFont, sizeof(lf), &lf) )
			return;
		LOGFONT lfBold = lf, lfItalic = lf, lfBoldItalic = lf;
		lfBold.lfWeight = FW_BOLD;
		lfItalic.lfItalic = 1;
		lfBoldItalic.lfWeight = FW_BOLD;
		lfBoldItalic.lfItalic = 1;
		m_hFonts[1] = CreateFontIndirect(&lfBold);
		m_hFonts[2] = CreateFontIndirect(&lfItalic);
		m_hFonts[3] = CreateFontIndirect(&lfBoldItalic);
	}
	// the font of bold | italic<<1; hFont if the variant could not be created
	HFONT font(int f) const { return (f & 3) && m_hFonts[f & 3] ? m_hFonts[f & 3] : hFont; }
	HFONT fontBold(bool bBold) const { return bBold ? m_hFonts[1] : hFont; }
};
