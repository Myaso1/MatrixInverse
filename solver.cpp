#include "solver.h"
#include <iostream>

void nullifyMatrix(Matrix& a, int n, int numThreads) {
    PthreadPool pool(std::max(0, numThreads - 1));
    constexpr int panel = 32;
    std::vector<double> cosines(panel * n);
    std::vector<double> sines(panel * n);

    for (int j0 = 0; j0 < n - 1; j0 += panel) {
        int jEnd = std::min(j0 + panel, n - 1);

        for (int j = j0; j < jEnd; ++j) {
            int pIdx = (j - j0) * n;
            double ajj = a[j][j];

            for (int i = j + 1; i < n; ++i) {
                double aij = a[i][j];
                double l = std::sqrt(ajj * ajj + aij * aij);
                if (std::abs(aij) < 1e-15 || l < 1e-14) {
                    a[i][j] = 2;
                    continue;
                }

                double cos = ajj / l;
                double sin = -aij / l;
                ajj = -sin * aij + cos * ajj;

                DoublePair t;
                t.d = cos;
                if (t.ll == 0) {
                    t.d = (sin > 0) ? 3 : 4;
                } else {
                    t.ll = (t.ll & ~1ULL) | ((uint64_t)(sin < 0) & 1ULL);
                }
                a[i][j] = t.d;

                cosines[pIdx + i] = cos;
                sines[pIdx + i] = sin;

                double* __restrict ri = a[i];
                double* __restrict rj = a[j];
                for (int k = j + 1; k < jEnd; ++k) {
                    double temp = ri[k];
                    ri[k] = sin * rj[k] + cos * temp;
                    rj[k] = cos * rj[k] - sin * temp;
                }
            }
            a[j][j] = ajj;
        }

        pool.parallelFor(jEnd, n, [&](int colStart, int colEnd) {
            constexpr int tile = 64;
            for (int tStart = colStart; tStart < colEnd; tStart += tile) {
                int tEnd = std::min(tStart + tile, colEnd);
                for (int j = j0; j < jEnd; ++j) {
                    int pIdx = (j - j0) * n;
                    double* __restrict rj = a[j];
                    for (int i = j + 1; i < n; ++i) {
                        if (a[i][j] == 2) continue;
                        double cos = cosines[pIdx + i];
                        double sin = sines[pIdx + i];
                        double* __restrict ri = a[i];
                        for (int k = tStart; k < tEnd; ++k) {
                            double temp = ri[k];
                            ri[k] = sin * rj[k] + cos * temp;
                            rj[k] = cos * rj[k] - sin * temp;
                        }
                    }
                }
            }
        }, 128);
    }
}

bool isDet0(const Matrix& a, int n) {
    for (int i = 0; i < n; i++) {
        if (fabs(a[i][i]) < 1e-15) {
            return true;
        }
    }
    return false;
}

void invertMatrix(const Matrix& a, Matrix& b, int n, int numThreads) {
    b.resize(n, n, 0);
    for (int i = 0; i < n; i++) {
        b[i][i] = 1;
    }

    PthreadPool pool(std::max(0, numThreads - 1));

    pool.parallelFor(0, n, [&](int colStart, int colEnd) {
        constexpr int tile = 64;
        DoublePair t;

        for (int tStart = colStart; tStart < colEnd; tStart += tile) {
            int tEnd = std::min(tStart + tile, colEnd);

            for (int j = 0; j < n - 1; ++j) {
                double* __restrict rj = b[j];
                for (int i = j + 1; i < n; ++i) {
                    double cos, sin;
                    t.d = a[i][j];
                    if (std::abs(t.d - 2) < 0.1) { continue; }
                    if (std::abs(t.d - 3) < 0.1) {
                        cos = 0; sin = 1;
                    } else if (std::abs(t.d - 4) < 0.1) {
                        cos = 0; sin = -1;
                    } else {
                        double sign = (t.ll & 1ULL) ? -1 : 1;
                        t.ll &= ~1ULL;
                        cos = t.d;
                        sin = sign * std::sqrt(1 - cos * cos);
                    }

                    double* __restrict ri = b[i];
                    for (int k = tStart; k < tEnd; ++k) {
                        double temp = ri[k];
                        ri[k] = sin * rj[k] + cos * temp;
                        rj[k] = cos * rj[k] - sin * temp;
                    }
                }
            }

            for (int i = n - 1; i >= 0; i--) {
                double diag = a[i][i];
                if (std::abs(diag) < 1e-15) { return; }
                double invDiag = 1.0 / diag;
                double* __restrict bi = b[i];

                for (int k = tStart; k < tEnd; ++k) {
                    bi[k] *= invDiag;
                }
                for (int row = i - 1; row >= 0; row--) {
                    double factor = a[row][i];
                    double* __restrict bRow = b[row];
                    for (int k = tStart; k < tEnd; k++) {
                        bRow[k] -= factor * bi[k];
                    }
                }
            }
        }
    }, 64);
}

double calculateError(const Matrix& a, const Matrix& b, int n) {
    double maxRowSum = 0;

    for (int i = 0; i < n; i++) {
        double rowSum = 0;
        
        for (int j = 0; j < n; j++) {
            double abij = 0;

            for (int k = 0; k < n; ++k) {
                abij += a[i][k] * b[k][j];
            }
            rowSum += std::abs(abij - ((i == j) ? 1 : 0));
        }
        maxRowSum = std::max(maxRowSum, rowSum);
    }
    return maxRowSum;
}