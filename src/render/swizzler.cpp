// out-of-line definitions for the XGraphics Swizzler

#include <xgraphics.h>

void Swizzler::Init(unsigned int width, unsigned int height, unsigned int depth)
{
    m_Width = width;
    m_Height = height;
    m_Depth = depth;
    m_MaskU = 0;
    m_MaskV = 0;
    m_MaskW = 0;
    m_u = 0;
    m_v = 0;
    m_w = 0;
    // deal the address's bits to u, v and w in turn, from the lowest. a
    // coordinate drops out once its size is covered
    unsigned int coordinate_bit = 1;
    unsigned int address_bit = 1;
    unsigned int dealt;
    do {
        dealt = 0;
        if (coordinate_bit < width) {
            m_MaskU |= address_bit;
            dealt = (address_bit <<= 1);
        }
        if (coordinate_bit < height) {
            m_MaskV |= address_bit;
            dealt = (address_bit <<= 1);
        }
        if (coordinate_bit < depth) {
            m_MaskW |= address_bit;
            dealt = (address_bit <<= 1);
        }
        coordinate_bit <<= 1;
    } while (dealt);
}

unsigned int Swizzler::SwizzleU(unsigned int value)
{
    unsigned int result = 0;
    for (unsigned int bit = 1; bit <= m_MaskU; bit <<= 1) {
        if (m_MaskU & bit) {
            result |= value & bit;
        } else {
            value <<= 1;
        }
    }
    return result;
}

unsigned int Swizzler::SwizzleV(unsigned int value)
{
    unsigned int result = 0;
    for (unsigned int bit = 1; bit <= m_MaskV; bit <<= 1) {
        if (m_MaskV & bit) {
            result |= value & bit;
        } else {
            value <<= 1;
        }
    }
    return result;
}
