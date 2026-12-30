
#include "glm/fwd.hpp"
#include "rendererResource.h"
#include "texture.h"
#include <cstddef>
#include <functional>
#include <glm/glm.hpp> // vec2/3/4, mat2/3/4, and most core functions
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H

///////////////////////////////////////// FONT /////////////////////
struct GlyphBitmap {
  // The raw pixel data (8-bit grayscale)
  std::vector<unsigned char> pixels;
  int width;
  int height;
  int advance_x; // Horizontal advance to the next character
  int bitmap_left;
  int bitmap_top;
  char c;
};

struct Charbuf {
  glm::vec4 uvRect;
  int width;
  int height;
  int advance;
  int bearing_left;
  char c;
};

/**
 * @brief A simple font loader class to encapsulate FreeType logic.
 */
class FontLoader {
public:
  // Constructor initializes the FreeType library
  FontLoader();
  // Destructor cleans up FreeType resources
  ~FontLoader();

  FontLoader(const FontLoader &) = delete;
  FontLoader &operator=(const FontLoader &) = delete;

  FontLoader(FontLoader &&other);

  FontLoader &operator=(FontLoader &&other) noexcept;
  /**
   * @brief Loads a font from a file and sets the size.
   * @param font_path The path to the font file (e.g.,
   * "arial.ttf").
   * @param font_size The desired font size in pixels.
   * @return True on success, false on failure.
   */
  bool load(const std::string &font_path, int font_size);

  /**
   * @brief Rasterizes a single character into a GlyphBitmap.
   * * @param char_code The character code to rasterize (e.g., 'A').
   * @return A GlyphBitmap struct containing the pixel data and metrics.
   */
  GlyphBitmap rasterize(char char_code) const;

private:
  void cleanup() {
    if (face) {
      FT_Done_Face(face);
      face = nullptr;
    }
    if (library) {
      FT_Done_FreeType(library);
      library = nullptr;
    }
  }
  FT_Library library;
  FT_Face face;
};

struct FontInfo {
  std::vector<GlyphBitmap> glyphs;
  int max_ascent = std::numeric_limits<int>::min();
  int max_descent = std::numeric_limits<int>::min();
  int max_cell_width = std::numeric_limits<int>::min();
  std::unordered_map<char, Charbuf> selector;
};

std::optional<FontLoader> loadFont(const std::filesystem::path &path, int size);
std::optional<GlyphBitmap> loadCharacterGlyph(const FontLoader &loader,
                                              char character);
////////////////////////////////////////////////////////////////////
struct FontCacheKey {
  std::string name;
  int size;
  bool operator==(const FontCacheKey &) const = default;
};

template <> struct std::hash<FontCacheKey> {
  std::size_t operator()(const FontCacheKey &key) const noexcept {
    std::size_t h1 = std::hash<std::string>{}(key.name);
    std::size_t h2 = std::hash<int>{}(key.size);
    return h1 ^ (h2 << 1);
  }
};

////////////////////////////////////////////////////////////////////
struct FontManager {
  void init(RendererResource *rc);
  void load(const std::string &name, const std::filesystem::path &fontPath,
            int size);
  void packGlyphsToTexture(std::vector<uint8_t> &atlas_data,
                           RendererResource *rc, FontInfo &info);
  FontInfo loadGlyphs(const std::filesystem::path &fontPath, int size);
  std::unique_ptr<Texture> atlas_texture;

  std::unordered_map<std::string, FontLoader> fontFamilyCache;
  std::unordered_map<FontCacheKey, FontInfo> fontInfoCache;
};
////////////////////////////////////////////////////////////////////
