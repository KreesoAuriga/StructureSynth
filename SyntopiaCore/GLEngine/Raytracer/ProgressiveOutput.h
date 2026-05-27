#pragma once

#include <QMutex>
#include <QImage>
#include <cmath>
#include "SyntopiaCore/Math/Vector3.h"

namespace SyntopiaCore {
	namespace GLEngine {	

		using namespace SyntopiaCore::Math;
	
		class ProgressiveOutput {
		public:
			ProgressiveOutput(int w, int h) : w(w), h(h), exposure(0) {
				mutex = new QMutex();
				colors = new Vector3f[w*h];
				weights = new double[w*h];
				for (int x = 0; x < w; x++) {	
					for (int y = 0; y < h; y++) {
						colors[x+y*w] = Vector3f(0,0,0);
						weights[x+y*w] = 0.0;
					}
				}
			}

			~ProgressiveOutput() {
				delete mutex;
				delete[] colors;
				delete[] weights;
			}

			void addIteration(Vector3f* newColors, double* newWeights) {
				mutex->lock();
				for (int x = 0; x < w; x++) {	
					for (int y = 0; y < h; y++) {	
						colors[x+y*w] = colors[x+y*w] + newColors[x+y*w];
						weights[x+y*w] = weights[x+y*w] + newWeights[x+y*w];
					}
				}
				mutex->unlock();
			};

			void addColumn(int x, Vector3f* newColors) {
				mutex->lock();
				for (int y = 0; y < h; y++) {	
						colors[x+y*w] = colors[x+y*w] + newColors[y];
						weights[x+y*w] = 1.0;
				}
				mutex->unlock();
			};

			void setExposure(double value) { exposure = value; }

			// Tonemaps linear HDR color to display range.
			int encode(float c)
			{
				if (exposure == 0) {
					if (c > 1) c = 1;
					return (int)(c * 255);
				}
				float out = 1.0f - expf(c * (float)-exposure);
				if (out < 0) out = 0;
				if (out > 1) out = 1;
				return (int)(out * 255);
			}


			QImage getImage() {
				QImage im(w,h, QImage::Format_RGB32);

				//mutex->lock();
				for (int y = 0; y < h; y++) {	
					QRgb* s = (QRgb*) im.scanLine(y);
					for (int x = 0; x < w; x++) {	
						Vector3f c = colors[x+y*w]/weights[x+y*w];
						*s = qRgb(encode(c.x()), encode(c.y()), encode(c.z()));
						s++;
					}
				}
				//mutex->unlock();
				return im;
			}

		private:
			int w;
			int h;
			double exposure;
			Vector3f* colors;
			double* weights;
			QMutex* mutex;
		};

	}
}

