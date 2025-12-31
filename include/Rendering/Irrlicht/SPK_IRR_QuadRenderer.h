//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2011														//
// Julien Fryer - julienfryer@gmail.com											//
// Thibault Lescoat - info-tibo <at> orange <dot> fr							//
//																				//
// This software is provided 'as-is', without any express or implied			//
// warranty.  In no event will the authors be held liable for any damages		//
// arising from the use of this software.										//
//																				//
// Permission is granted to anyone to use this software for any purpose,		//
// including commercial applications, and to alter it and redistribute it		//
// freely, subject to the following restrictions:								//
//																				//
// 1. The origin of this software must not be misrepresented; you must not		//
//    claim that you wrote the original software. If you use this software		//
//    in a product, an acknowledgment in the product documentation would be		//
//    appreciated but is not required.											//
// 2. Altered source versions must be plainly marked as such, and must not be	//
//    misrepresented as being the original software.							//
// 3. This notice may not be removed or altered from any source distribution.	//
//////////////////////////////////////////////////////////////////////////////////

#ifndef H_SPK_IRR_QUADRENDERER
#define H_SPK_IRR_QUADRENDERER

#include "Rendering/Irrlicht/SPK_IRR_Renderer.h"
#include "Extensions/Renderers/SPK_QuadRenderBehavior.h"
#include "Extensions/Renderers/SPK_Oriented3DRenderBehavior.h"

namespace SPK
{
	namespace IRR
	{
		/**
		* @class IRRQuadRenderer
		* @brief A Renderer drawing particles as quads with Irrlicht
		*
		* The orientation of the quads depends on the orientation parameters set.
		* <br>
		* Below are the parameters of Particle that are used in this Renderer (others have no effects) :
		* <ul>
		* <li>SPK::PARAM_ANGLE</li>
		* <li>SPK::PARAM_TEXTURE_INDEX (only if not in TEXTURE_NONE mode)</li>
		* </ul>
		*/
		class SPK_IRR_PREFIX IRRQuadRenderer : public IRRRenderer,
			public QuadRenderBehavior,
			public Oriented3DRenderBehavior
		{
			SPK_IMPLEMENT_OBJECT(IRRQuadRenderer)

			SPK_START_DESCRIPTION
			SPK_PARENT_ATTRIBUTES(IRRRenderer)
			SPK_ATTRIBUTE("ScaleX", ATTRIBUTE_TYPE_FLOAT)
			SPK_ATTRIBUTE("ScaleY", ATTRIBUTE_TYPE_FLOAT)
			SPK_ATTRIBUTE("TextureAtlasDimensionX", ATTRIBUTE_TYPE_INT32)
			SPK_ATTRIBUTE("TextureAtlasDimensionY", ATTRIBUTE_TYPE_INT32)
			SPK_ATTRIBUTE("textureAtlasW", ATTRIBUTE_TYPE_FLOAT)
			SPK_ATTRIBUTE("textureAtlasH", ATTRIBUTE_TYPE_FLOAT)
			SPK_ATTRIBUTE("texturingMode", ATTRIBUTE_TYPE_INT32)
			SPK_END_DESCRIPTION
		protected:

			virtual void innerImport(const IO::Descriptor& descriptor) override
			{
				IRR::IRRRenderer::innerImport(descriptor);
				const IO::Attribute* attrib = NULL;
				if (attrib = descriptor.getAttribute("ScaleX"))
					 scaleX =(attrib->getValue<float>());
				if (attrib = descriptor.getAttribute("ScaleY"))
					scaleY = (attrib->getValue<float>());
				if (attrib = descriptor.getAttribute("TextureAtlasDimensionX"))
					textureAtlasNbX = (attrib->getValue<int32>());
				if (attrib = descriptor.getAttribute("TextureAtlasDimensionY"))
					textureAtlasNbY = (attrib->getValue<int32>());
				if (attrib = descriptor.getAttribute("textureAtlasW"))
					textureAtlasW = (attrib->getValue<float>());
				if (attrib = descriptor.getAttribute("textureAtlasH"))
					textureAtlasH = (attrib->getValue<float>());
				if (attrib = descriptor.getAttribute("texturingMode"))
					setTexturingMode((TextureMode)(attrib->getValue<int32>()));


			}
			virtual void innerExport(IO::Descriptor& descriptor) const override
			{
				IRR::IRRRenderer::innerExport(descriptor);
				IO::Attribute* attrib = NULL;
				attrib = descriptor.getAttribute("ScaleX");
				if (attrib) attrib->setValue(scaleX);
				attrib = descriptor.getAttribute("ScaleY");
				if (attrib) attrib->setValue(scaleY);
				attrib = descriptor.getAttribute("TextureAtlasDimensionX");
				if (attrib) attrib->setValue((int32)textureAtlasNbX);
				attrib = descriptor.getAttribute("TextureAtlasDimensionY");
				if (attrib) attrib->setValue((int32)textureAtlasNbY);
				attrib = descriptor.getAttribute("textureAtlasW");
				if (attrib) attrib->setValue(textureAtlasW);
				attrib = descriptor.getAttribute("textureAtlasH");
				if (attrib) attrib->setValue(textureAtlasH);
				attrib = descriptor.getAttribute("texturingMode");
				if (attrib) attrib->setValue((int32)texturingMode);
			}
		public:

			/**
			* @brief Creates and registers a new IRRQuadRenderer
			* @param d : the Irrlicht device
			* @param scaleX the scale of the width of the quad
			* @param scaleY the scale of the height of the quad
			* @return A new registered IRRQuadRenderer
			*/
			static  Ref<IRRQuadRenderer> create(irr::IrrlichtDevice* d = NULL, float scaleX = 1.0f, float scaleY = 1.0f);

			//////////////
			// Textures //
			//////////////

			/**
			* @brief Sets the texture to map on particles
			*
			* Note that this only works with points being rendered as SPK::POINT_SPRITE
			*
			* @param texture : the texture to set
			*/
			void setTexture(irr::video::ITexture* texture);

			/**
			* @brief Gets the texture of this renderer
			* @return the texture of this renderer
			*/
			irr::video::ITexture* getTexture() const;

			virtual bool setTexturingMode(TextureMode mode);

			/**
			* @brief Sets the atlas dimension of the texture in an Irrlicht way
			*
			* see setQuadAtlasDimension(unsigned int,unsigned int) for more information
			*
			* @param dim : the atlas dimension of the texture
			*/
			void setAtlasDimensions(irr::core::dimension2du dim);
			using QuadRenderBehavior::setAtlasDimensions;

			/**
			* @brief Gets the atlas dimension of the texture in an Irrlicht way
			* @return the atlas dimension of the texture
			*/
			inline irr::core::dimension2du getAtlasDimensions() const;

			/**
			* @brief Gets the material texture layer
			* @return the material texture layer
			*/
			irr::video::SMaterialLayer& getMaterialLayer();

			/**
			* @brief Gets the material texture layer in a constant way
			* @return the material texture layer
			*/
			const irr::video::SMaterialLayer& getMaterialLayer() const;

		private:

			static const size_t NB_INDICES_PER_PARTICLE = 6;
			static const size_t NB_VERTICES_PER_PARTICLE = 4;

			IRRQuadRenderer(irr::IrrlichtDevice* d = NULL, float scaleX = 1.0f, float scaleY = 1.0f);
			IRRQuadRenderer(const IRRQuadRenderer& renderer);

			virtual RenderBuffer* attachRenderBuffer(const Group& group) const;

			virtual void render(const Group& group, const DataSet* dataSet, RenderBuffer* renderBuffer) const;
			virtual void update(Group& group, DataSet* dataSet) const;
			virtual void computeAABB(Vector3D& AABBMin, Vector3D& AABBMax, const Group& group, const DataSet* dataSet) const;

			void FillBufferColorAndVertex(const Particle& particle, IRRBuffer& renderBuffer) const;	// Fills Irrlicht buffer with color and position
			void FillBufferColorAndVertex(const Particle& particle, IRRBuffer& renderBuffer, int position, bool rotateandscale, bool computeorientation) const;
			void FillBufferTextureAtlas(const Particle& particle, IRRBuffer& renderBuffer) const;		// Fills Irrlicht buffer with atlas texture coordinates
			void FillBufferTextureAtlas(const Particle& particle, IRRBuffer& renderBuffer, int position) const;
			mutable void (IRRQuadRenderer::* renderParticle)(const Particle&, IRRBuffer& renderBuffer, int it, bool computeorientation) const;	// pointer to the right render method

			void renderBasic(const Particle& particle, IRRBuffer& renderBuffer, int it, bool computeorientation) const;		// Rendering for particles with texture or no texture
			void renderRot(const Particle& particle, IRRBuffer& renderBuffer, int it, bool computeorientation) const;			// Rendering for particles with texture or no texture and rotation
			void renderAtlas(const Particle& particle, IRRBuffer& renderBuffer, int it, bool computeorientation) const;		// Rendering for particles with texture atlas
			void renderAtlasRot(const Particle& particle, IRRBuffer& renderBuffer, int it, bool computeorientation) const;	// Rendering for particles with texture atlas and rotation
		};


		inline Ref<IRRQuadRenderer> IRRQuadRenderer::create(irr::IrrlichtDevice* d, float scaleX, float scaleY)
		{
			return SPK_NEW(IRRQuadRenderer, d, scaleX, scaleY);
		}

		inline void IRRQuadRenderer::setTexture(irr::video::ITexture* texture)
		{
			material.TextureLayer[0].Texture = texture;
		}

		inline irr::video::ITexture* IRRQuadRenderer::getTexture() const
		{
			return material.TextureLayer[0].Texture;
		}

		inline void IRRQuadRenderer::setAtlasDimensions(irr::core::dimension2du dim)
		{
			setAtlasDimensions(dim.Width, dim.Height);
		}

		inline irr::core::dimension2du IRRQuadRenderer::getAtlasDimensions() const
		{
			return irr::core::dimension2du(textureAtlasNbX, textureAtlasNbY);
		}

		inline irr::video::SMaterialLayer& IRRQuadRenderer::getMaterialLayer()
		{
			return material.TextureLayer[0];
		}

		inline const irr::video::SMaterialLayer& IRRQuadRenderer::getMaterialLayer() const
		{
			return material.TextureLayer[0];
		}

		inline void IRRQuadRenderer::FillBufferColorAndVertex(const Particle& particle, IRRBuffer& renderBuffer) const
		{
			// According to Irrlicht coordinates system, quads are drawn in clockwise order
			// Note that the quad side points towards the left as it is a left handed system
			renderBuffer.setNextVertex(particle.position());
			float size = particle.getParam(PARAM_SCALE);
			renderBuffer.setNextScale(scaleX * size, scaleY * size);
			renderBuffer.setNextColor(particle.getColor());
		}
		inline void IRRQuadRenderer::FillBufferColorAndVertex(const Particle& particle, IRRBuffer& renderBuffer, int position, bool rotateandscale, bool computeorientation) const
		{





			float size = particle.getParam(PARAM_SCALE);
			renderBuffer.setScale(scaleX * size, scaleY * size, position);

			renderBuffer.setVertex(particle.position(), position);

			renderBuffer.setColor(particle.getColor(), position);
		}
		inline void IRRQuadRenderer::FillBufferTextureAtlas(const Particle& particle, IRRBuffer& renderBuffer) const
		{
			computeAtlasCoordinates(particle);

			renderBuffer.setNextTexCoords(textureAtlasU0(), textureAtlasV0());
		}
		inline void IRRQuadRenderer::FillBufferTextureAtlas(const Particle& particle, IRRBuffer& renderBuffer, int position) const
		{

			int ltextureIndex = static_cast<int>(particle.getParamNC(PARAM_TEXTURE_INDEX));
			float latlasU1;
			float latlasV0;
			float latlasV1;
			float latlasU0;
			latlasU0 = latlasU1 = static_cast<float>(ltextureIndex % textureAtlasNbX) / textureAtlasNbX;
			latlasV0 = latlasV1 = static_cast<float>(ltextureIndex / textureAtlasNbX) / textureAtlasNbY;
			latlasU1 += textureAtlasW;
			latlasV1 += textureAtlasH;

			renderBuffer.setTexCoords(latlasU0, latlasV0, position);
		}
	}
}

#endif
