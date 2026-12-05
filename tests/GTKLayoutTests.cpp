#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <optional>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <gtk/gtk.h>
#include "ScintillaTypes.h"
#include "Geometry.h"
#include "Platform.h"

using namespace Scintilla;
using namespace Scintilla::Internal;

namespace {
void require(bool condition, const char *message) {
	if (!condition) throw std::runtime_error(message);
}
class TestScreenLine final : public IScreenLine {
public:
	std::string text;
	std::shared_ptr<Font> font = Font::Allocate(FontParameters("Sans", 14));
	std::shared_ptr<Font> large = Font::Allocate(FontParameters("Sans", 24, FontWeight::Bold));
	bool rtl = false, styled = false;
	size_t represented = std::string::npos;
	double representationWidth = 0;
	bool RightToLeft() const noexcept override { return rtl; }
	std::string_view Text() const override { return text; }
	size_t Length() const override { return text.size(); }
	size_t RepresentationCount() const override { return represented < text.size(); }
	XYPOSITION Width() const override { return 400; }
	XYPOSITION Height() const override { return 50; }
	XYPOSITION TabWidth() const override { return 120; }
	XYPOSITION TabWidthMinimumPixels() const override { return 1; }
	const Font *FontOfPosition(size_t position) const override { return styled && position >= 2 ? large.get() : font.get(); }
	XYPOSITION RepresentationWidth(size_t position) const override { return position == represented ? representationWidth : 0; }
	XYPOSITION TabPositionAfter(XYPOSITION x) const override { return (std::floor(x / 120) + 1) * 120; }
};
}

int main(int argc, char **argv) {
	try {
		auto surface = Surface::Allocate(Technology::Default);
		surface->Init(static_cast<WindowID>(nullptr));
		surface->SetMode(SurfaceMode(65001, false));
		TestScreenLine line;
		line.text = u8"אבגדה";
		auto ltr = surface->Layout(&line);
		const auto selected = ltr->FindRangeIntervals(2, 8);
		require(!selected.empty(), "Hebrew selection has no visual range");
		const double left = selected.front().left;
		line.rtl = true;
		auto rtl = surface->Layout(&line);
		require(rtl->XFromPosition(2) > rtl->XFromPosition(4) &&
			rtl->XFromPosition(4) > rtl->XFromPosition(6), "Hebrew carets are not in visual RTL order");
		require(rtl->FindRangeIntervals(2, 8).front().left - left > 250, "RTL paragraph is not right aligned");
		for (size_t position : {size_t(2), size_t(4), size_t(6)}) {
			const auto ranges = rtl->FindRangeIntervals(position, position + 2);
			require(ranges.size() == 1, "One Hebrew character has unexpected visual ranges");
			const auto hit = rtl->PositionFromX((ranges[0].left + ranges[0].right) / 2, true);
			require(hit == position, "Visual hit does not select the original Hebrew character");
		}
		line.text.clear();
		require(std::abs(surface->Layout(&line)->XFromPosition(0) - 400) < 1, "Empty RTL caret is not at the right edge");
		line.rtl = false;
		line.text = "a\tb";
		auto tabs = surface->Layout(&line);
		require(std::abs(tabs->XFromPosition(2) - 120) < 1, "Custom tab stop does not retain its logical width");
		line.text = "a\1b";
		line.represented = 1; line.representationWidth = 40;
		auto representation = surface->Layout(&line);
		require(std::abs(representation->XFromPosition(2) - representation->XFromPosition(1) - 40) < 1,
			"Control representation does not reserve its full width");
		line.represented = std::string::npos;
		line.text = "aaaa";
		const auto small = surface->Layout(&line)->XFromPosition(4);
		line.styled = true;
		require(surface->Layout(&line)->XFromPosition(4) > small + 8, "Per-run font size is lost during full-line shaping");
		line.styled = false;
		line.text = u8"abc אבג def";
		const auto mixed = surface->Layout(&line)->FindRangeIntervals(0, 6);
		require(mixed.size() >= 2, "Mixed-direction selection did not split into visual ranges");

		auto image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 420, 70);
		auto cairo = cairo_create(image);
		cairo_set_source_rgb(cairo, 1, 1, 1); cairo_paint(cairo);
		surface->Init(static_cast<SurfaceID>(cairo), static_cast<WindowID>(nullptr));
		line.rtl = true;
		std::vector<ColourRGBA> colours(line.Length(), ColourRGBA(255, 0, 0));
		for (size_t position = 4; position < 10; ++position) colours[position] = ColourRGBA(0, 0, 255);
		surface->DrawTextLayout(&line, colours, Point(0, 35));
		cairo_surface_flush(image);
		const auto pixels = reinterpret_cast<const uint32_t *>(cairo_image_surface_get_data(image));
		const int stride = cairo_image_surface_get_stride(image) / 4;
		int red = 0, blue = 0, first = 420, last = 0;
		for (int y = 0; y < 70; ++y) for (int x = 0; x < 420; ++x) {
			const auto pixel = pixels[y * stride + x];
			const auto r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
			if (r > 160 && g < 120 && b < 120) ++red;
			if (b > 160 && g < 120 && r < 120) ++blue;
			if (g < 120) { first = std::min(first, x); last = std::max(last, x); }
		}
		require(red > 10 && blue > 10, "Full-line drawing lost Latin or Hebrew foreground colours");
		require(first > 200 && last <= 400, "Rendered RTL ink and caret alignment disagree");
		if (argc > 1) require(cairo_surface_write_to_png(image, argv[1]) == CAIRO_STATUS_SUCCESS, "PNG capture failed");
		surface->Release(); cairo_destroy(cairo); cairo_surface_destroy(image);
		std::cout << "PASS: Pango RTL caret, hit, split selection, blank line, custom tab, representation, styles and coloured Cairo drawing\n";
		return 0;
	} catch (const std::exception &error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
