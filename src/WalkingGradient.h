/**
 * @file WalkingGradient.h
 * 
 * WalkingGradient header file
 */
#pragma once

#include <vector>


/**
 * Definition of the WGSettings struct
 * 
 * Settings used to generate a walking gradient
 */
struct WGSettings {
    int width, height, sampleCount;
    float seamHeight, variance, steepness;
    bool isCorner;
};


/**
 * Definition of the WalkingGradient class
 * 
 * description
 */
class WalkingGradient {
    public:

        /**
         * Constructs a walking gradient based on given settings
         * 
         * @param wgs walking gradient settings
         */
        explicit WalkingGradient(const WGSettings& wgs);

        float getValue(int x, int y) const;

        int getWidth() const { return width; }
        int getHeight() const { return height; }


        /**
         * Replaces all mapped gradient values g to 1.0 - g
         * 
         * Conserves gradient value's position
         */
        void invert();


        /**
         * Flips gradient values around the X axis
         */
        void flipY();


        /**
         * Flips gradient values around the Y axis
         */
        void flipX();


        /**
         * Transposes gradient like a 2D matrix (width and height are swapped)
         */
        void transpose();


        /**
         * Saves a grayscale image of the gradient to the cwd
         * 
         * File name: debug_walking_gradient.png
         */
        void debug() const;

    private:
        std::vector<float> data;
        int width, height;
};