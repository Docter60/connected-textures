/**
 * @file CTFactory.h
 * 
 * CTFactory header file
 */
#pragma once

#include <filesystem>
#include <vector>

class WalkingGradient;

namespace fs = std::filesystem;


/**
 * Definition of the CTSettings struct
 * 
 * Settings used to generate a connected texture
 */
struct CTSettings {
    int sampleCount = 129;
    float variance = 5.0f;
    float steepness = 10.0f;
    float seamHeight = 64.0f;
};

struct ImageData {
    std::vector<unsigned char> pixels;
    int x = 0, y = 0, c = 0;
};


/**
 * Definition of the CTFactory class
 * 
 * Generates a sheet of connected tile textures from two base textures
 */
class CTFactory {
    public:
        static constexpr int OUTPUT_TILE_WIDTH = 5;
        static constexpr int OUTPUT_TILE_HEIGHT = 3;

        /**
         * Loads the two base images and validates them against the settings
         * 
         * @param topImagePath file path to top image
         * @param bottomImagePath file path to bottom image
         * @param props connected texture generation settings
         * @throws std::runtime_error if an image cannot be loaded or the inputs are invalid
         */
        CTFactory(const fs::path& topImagePath, const fs::path& bottomImagePath, const CTSettings& props);


        /**
         * Generates every connected tile and writes the sheet to outImagePath
         * 
         * @param outImagePath file path to output image
         * @throws std::runtime_error if the output image cannot be written
         */
        void generate(const fs::path& outImagePath);
    
    private:
        ImageData topImage, bottomImage, outImage;
        CTSettings props;

        /**
         * Uses color blending to apply a connected texture to the output image
         * 
         * @param g a walking gradient determining how the textures should blend
         * @param xOffset the starting x position on the output image to draw to
         * @param yOffset the starting y position on the output image to draw to
         * @param inverse if true, will swap top and bottom image
         */
        void applyTileBlend(const WalkingGradient& g, int xOffset, int yOffset, bool inverse = false);


        /**
         * Copies one of the base tiles into the output image
         * 
         * @param topImage if true, use top image, otherwise use bottom image
         * @param xOffset the starting x position on the output image to draw to
         * @param yOffset the starting y position on the output image to draw to
         */
        void applyBaseTile(bool useTopImage, int xOffset, int yOffset);


        /**
         * Tile functions used for generating each connected tile texture
         * 
         * Entry points for threads
         */
        void generateNETile();
        void generateNWTile();
        void generateSETile();
        void generateSWTile();
        void generateNTile();
        void generateSTile();
        void generateETile();
        void generateWTile();
        void generateNEInverseTile();
        void generateNWInverseTile();
        void generateSEInverseTile();
        void generateSWInverseTile();
};
