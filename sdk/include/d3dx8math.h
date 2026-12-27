// the game's Matrix has the same layout as D3DMATRIX, so D3DX accepts it
// directly
#ifndef D3DX8MATH_H
#define D3DX8MATH_H
#include <d3d8types.h>

#include "math/matrix.h"

struct D3DXVECTOR3 : public D3DVECTOR {
    D3DXVECTOR3()
    {
    }
    D3DXVECTOR3(float x_, float y_, float z_)
    {
        x = x_;
        y = y_;
        z = z_;
    }
};

struct D3DXVECTOR4 {
    float x;
    float y;
    float z;
    float w;

    D3DXVECTOR4()
    {
    }
    D3DXVECTOR4(float x_, float y_, float z_, float w_)
    {
        x = x_;
        y = y_;
        z = z_;
        w = w_;
    }
};

struct D3DXMATRIX : public Matrix {
};

// a D3DCOLOR's channels, each from 0 to 1
struct D3DXCOLOR {
    float r;
    float g;
    float b;
    float a;

    D3DXCOLOR(D3DCOLOR argb)
    {
        const float f = 1.0F / 255.0F;
        r = f * (float)(unsigned char)(argb >> 16);
        g = f * (float)(unsigned char)(argb >> 8);
        b = f * (float)(unsigned char)argb;
        a = f * (float)(unsigned char)(argb >> 24);
    }
    operator float *()
    {
        return &r;
    }
};

extern "C" {
// each call sets *out and returns out. out may also be m, a or b
Matrix *__stdcall D3DXMatrixTranspose(Matrix *out, const Matrix *m);
Matrix *__stdcall D3DXMatrixScaling(Matrix *out, float x, float y, float z);
// turn x toward y by angle, in radians
Matrix *__stdcall D3DXMatrixRotationZ(Matrix *out, float angle);
// set *out to a * b, which applies a and then b to a row
Matrix *__stdcall D3DXMatrixMultiply(Matrix *out, const Matrix *a,
                                     const Matrix *b);
}

#endif
