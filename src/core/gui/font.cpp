
#include "font.h"
#include <cmath>
#include <memory>
#include <vector>

FontLoader::FontLoader() : library(nullptr), face(nullptr) {
  if (FT_Init_FreeType(&library)) {
    std::cout << "Error initializing FreeType library" << std::endl;
    // Handle error, maybe throw an exception
  }
}

// Destructor cleans up FreeType resources
FontLoader::~FontLoader() { cleanup(); }

FontLoader::FontLoader(FontLoader &&other)
    : library(std::exchange(other.library, nullptr)),
      face(std::exchange(other.face, nullptr)) {}

FontLoader &FontLoader::operator=(FontLoader &&other) noexcept {
  if (this != &other) {
    cleanup();
    library = std::exchange(other.library, nullptr);
    face = std::exchange(other.face, nullptr);
  }
  return *this;
}

/**
 * @brief Loads a font from a file and sets the size.
 * @param font_path The path to the font file (e.g., "arial.ttf").
 * @param font_size The desired font size in pixels.
 * @return True on success, false on failure.
 */
bool FontLoader::load(const std::string &font_path, int font_size) {
  if (FT_New_Face(library, font_path.c_str(), 0, &face)) {
    std::cerr << "Error loading font file: " << font_path << std::endl;
    return false;
  }

  // Set the font size in pixels. The value is 64x the pixel size because
  // FreeType uses 26.6 fixed-point format for internal calculations.
  if (FT_Set_Pixel_Sizes(face, 0, font_size)) {
    std::cerr << "Error setting font size to " << font_size << std::endl;
    return false;
  }

  return true;
}

/**
 * @brief Rasterizes a single character into a GlyphBitmap.
 * * @param char_code The character code to rasterize (e.g., 'A').
 * @return A GlyphBitmap struct containing the pixel data and metrics.
 */
GlyphBitmap FontLoader::rasterize(char char_code) const {
  GlyphBitmap bitmap;

  // Load the glyph for the character into the face's glyph slot
  if (FT_Load_Char(face, char_code, FT_LOAD_RENDER)) {
    std::cerr << "Error loading glyph for character: " << char_code
              << std::endl;
    return bitmap;
  }

  // Get a pointer to the glyph slot. This holds the bitmap data.
  FT_GlyphSlot slot = face->glyph;
  FT_Bitmap ft_bitmap = slot->bitmap;

  // Populate our custom struct with the metrics and pixel data
  bitmap.width = ft_bitmap.width;
  bitmap.height = ft_bitmap.rows;
  bitmap.advance_x =
      slot->advance.x / 64; // Convert from 26.6 fixed-point to pixels
  bitmap.bitmap_left = slot->bitmap_left;
  bitmap.bitmap_top = slot->bitmap_top;

  // Copy the pixel data into our vector
  bitmap.pixels.resize(bitmap.width * bitmap.height);
  for (int y = 0; y < bitmap.height; ++y) {
    for (int x = 0; x < bitmap.width; ++x) {
      // FreeType bitmaps are 8-bit grayscale, where 0 is transparent and 255
      // is opaque.
      bitmap.pixels[y * bitmap.width + x] =
          ft_bitmap.buffer[y * ft_bitmap.pitch + x];
    }
  }

  return bitmap;
}

struct ShelfPacker {
  struct RowInfo {
    int num;
    int height;
  };
  std::vector<RowInfo> rowInfo;
};

std::optional<FontLoader> loadFont(const std::filesystem::path &fontPath,
                                   int size) {

  FontLoader font_loader;
  if (!font_loader.load(fontPath, size)) {
    std::cerr << "Failed to load font. Please ensure '" << fontPath
              << "' exists." << std::endl;
    return std::nullopt;
  }
  return std::move(font_loader);
}

std::optional<GlyphBitmap> loadCharacterGlyph(const FontLoader &loader,
                                              char character) {

  GlyphBitmap glyph = loader.rasterize(character);
  glyph.c = character;

  if (glyph.pixels.empty()) {
    std::cerr << "Failed to rasterize character." << std::endl;
    return std::nullopt;
  }
  return glyph;
}

ShelfPacker shelf;

void FontManager::init(RendererResource *rc) {

  // load glyphs into a texture that has a size based on number of glyphs, every
  // cell is the same size in width and height, glyphs are aligned on baseline
  // in each row
  std::vector<uint8_t> atlas_data(2048 * 2048, 0);
  for (auto &[key, f_info] : fontInfoCache) {
    packGlyphsToTexture(atlas_data, rc, f_info);
  }
  // packGlyphsToTexture(atlas_data, rc, info3);
  // packGlyphsToTexture(atlas_data, rc, info);

  atlas_texture = std::make_unique<Texture>(
      rc->device, 2048, 2048, 1, TextureDimension::TEX_2D,
      WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst,
      WGPUTextureFormat_R8Unorm);

  WGPUTextureView default_diffuse_texture_view = atlas_texture->createView();
  atlas_texture->setDefaultTextureView(default_diffuse_texture_view);

  atlas_texture->setBufferData(atlas_data);
  atlas_texture->uploadToGPU(rc->queue);
}

void FontManager::load(const std::string &name,
                       const std::filesystem::path &fontPath, int size) {
  FontCacheKey key{.name = name, .size = size};
  fontInfoCache[key] = loadGlyphs(fontPath, size);
}

void FontManager::packGlyphsToTexture(std::vector<uint8_t> &atlas_data,
                                      RendererResource *rc, FontInfo &info) {

  auto max_cell_height = (info.max_ascent + info.max_descent);
  int pen_x = 0;
  int pen_y = 0;
  for (const auto &r : shelf.rowInfo) {
    pen_y += r.height;
  }

  shelf.rowInfo.push_back({0, max_cell_height});
  for (int k = 0; k < info.glyphs.size(); ++k) {

    auto &g_info = info.glyphs[k];
    int g_width = g_info.width;

    if (pen_x + g_width + 1 > 2048) {
      pen_x = 0;
      pen_y += max_cell_height;
      shelf.rowInfo.push_back({0, max_cell_height});
    }

    info.selector[g_info.c] = {{pen_x / 2048.0f, pen_y / 2048.0f,
                                g_width / 2048.0f, max_cell_height / 2048.0f},
                               g_width,
                               max_cell_height,
                               g_info.advance_x,
                               g_info.bitmap_left,
                               g_info.c};

    int offsety = (info.max_ascent - g_info.bitmap_top);

    for (int y = 0; y < g_info.height; ++y) {
      for (int x = 0; x < g_width; ++x) {

        atlas_data[(pen_y + offsety + y) * 2048 + (pen_x + x)] =
            g_info.pixels[y * g_width + x];
      }
    }
    pen_x += g_width + 1;
  }
}

FontInfo FontManager::loadGlyphs(const std::filesystem::path &fontPath,
                                 int size) {
  FontInfo info;

  info.max_ascent = std::numeric_limits<int>::min();
  info.max_descent = std::numeric_limits<int>::min();
  info.max_cell_width = std::numeric_limits<int>::min();

  auto loader = loadFont(fontPath, size);
  if (!loader.has_value()) {
    std::cout << "Failed to load" << fontPath.string() << "as font\n";
  }
  for (int i = 0; i < 128; ++i) {
    auto f = loadCharacterGlyph(loader.value(), i);
    if (f.has_value()) {
      GlyphBitmap g = f.value();

      info.glyphs.push_back(g);
      info.max_cell_width =
          std::max(info.max_cell_width, g.width + g.bitmap_left);
      info.max_ascent = std::max(info.max_ascent, g.bitmap_top);
      info.max_descent = std::max(info.max_descent, g.height - g.bitmap_top);
    } else {
      if (i == 32) {
        std::cout << "Failed to face for glyph " << i << std::endl;
        GlyphBitmap g{.width = 20,
                      .height = 10,
                      .advance_x = 30,
                      .bitmap_left = 0,
                      .bitmap_top = 0,
                      .c = ' '};
        g.pixels = std::vector<uint8_t>(g.width * g.height, 0);

        info.glyphs.push_back(g);
      }
    }
  }

  return info;
}
