//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2013 - Julien Fryer - julienfryer@gmail.com				//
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

#include <SPARK.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <sstream>
#include <typeinfo>
#include "Rendering/Irrlicht/SPK_IRR_GpuGroupBackend.h"
#include "Rendering/Irrlicht/SPK_IRR_QuadRenderer.h"
#include "Rendering/Irrlicht/SPK_IRR_PointRenderer.h"
#include "Rendering/Irrlicht/SPK_IRR_LineRenderer.h"
#include "Rendering/Irrlicht/SPK_IRR_TrailRenderer.h"

namespace SPK
{
namespace IRR
{
	namespace
	{
		/** @brief Whether a modifier keeps data per particle, and so takes one of modData's two places */
		bool keepsParticleData(const Modifier* modifier)
		{
			return dynamic_cast<const RandomForce*>(modifier) != NULL || dynamic_cast<const DomainForce*>(modifier) != NULL;
		}

		struct Kernels
		{
			irr::s32 reset;
			irr::s32 updatePre;
			irr::s32 updatePost;
			irr::s32 birth;
			irr::s32 compactQuad;
			irr::s32 compactPoint;
			irr::s32 compactLine;
			irr::s32 finalizeArgs;
			irr::s32 sortInit;
			irr::s32 sortStep;
			irr::s32 sortScatter;
			irr::s32 recentre;
			irr::s32 resetRequests;
			irr::s32 emitRequests;
			irr::s32 gridClear;
			irr::s32 gridCount;
			irr::s32 gridPrefixBlock;
			irr::s32 gridPrefixFinal;
			irr::s32 gridScatter;
			irr::s32 collide;
			irr::s32 fieldClear;
			irr::s32 lattice;
			irr::u32 rendererCount;	// material renderer count right after compiling; a lower count means a new driver at the same address
			bool tried;
			Kernels() : reset(-1), updatePre(-1), updatePost(-1), birth(-1), compactQuad(-1), compactPoint(-1), compactLine(-1), finalizeArgs(-1),
				sortInit(-1), sortStep(-1), sortScatter(-1), recentre(-1), resetRequests(-1), emitRequests(-1),
				gridClear(-1), gridCount(-1), gridPrefixBlock(-1), gridPrefixFinal(-1), gridScatter(-1), collide(-1), fieldClear(-1), lattice(-1),
				rendererCount(0), tried(false) {}
			bool ok() const
			{
				return reset >= 0 && updatePre >= 0 && updatePost >= 0 && birth >= 0 && compactQuad >= 0 && compactPoint >= 0 && compactLine >= 0
					&& finalizeArgs >= 0 && sortInit >= 0 && sortStep >= 0 && sortScatter >= 0 && recentre >= 0
					&& resetRequests >= 0 && emitRequests >= 0 && gridClear >= 0 && gridCount >= 0
					&& gridPrefixBlock >= 0 && gridPrefixFinal >= 0 && gridScatter >= 0 && collide >= 0
					&& fieldClear >= 0 && lattice >= 0;
			}
		};

		inline unsigned int nextPow2(unsigned int v)
		{
			unsigned int p = 1;
			while (p < v) p <<= 1;
			return p < 2 ? 2 : p;
		}

		std::map<irr::video::IVideoDriver*, Kernels> g_kernels;
		IRRGpuGroupBackend::RenderLock g_defaultRenderLock;

		// The dispatching thread publishes its constants for the shared callback; thread_local since
		// System::innerUpdate may step groups in parallel.
		thread_local const IRRGpuGroupBackend::TickConstants* g_currentConstants = NULL;

		const unsigned int UPDATE_THREADS = 256;
		const unsigned int BIRTH_THREADS = 64;
		const unsigned int LATTICE_THREADS = 64;
		const unsigned int MAX_DISPATCH_GROUPS = 65535;

		inline std::string className(const SPKObject* o)
		{
			return o ? std::string(const_cast<SPKObject*>(o)->getDescription().getClassName()) : std::string("null");
		}

		inline float bitsToFloat(unsigned int u) { float f; std::memcpy(&f, &u, 4); return f; }
		inline unsigned int floatToBits(float f) { unsigned int u; std::memcpy(&u, &f, 4); return u; }
		// Inverse of orderedFloatBits() in SparkParticlesShared.hlsli.
		inline float orderedBitsToFloat(unsigned int u) { return bitsToFloat((u & 0x80000000u) ? (u & 0x7FFFFFFFu) : ~u); }
		inline Color colorFromARGB(unsigned int argb)
		{
			return Color((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, (argb >> 24) & 0xFF);
		}

		// One callback class per distinct set of cbuffer members a kernel's compiled code actually
		// reads (fxc strips the rest, so setting them by name would just log "not found" every tick).
		// Kernels sharing an identical read set share a class; a kernel reading none gets NULL instead.
		class SparkKernelCallback : public irr::video::IShaderConstantSetCallBack
		{
		protected :
			static void setF(irr::video::IMaterialRendererServices* s, const char* name, const float* v, int n)
			{
				irr::s32 id = s->getComputeShaderConstantID(name);
				if (id >= 0) s->setComputeShaderConstant(id, v, n);
			}
			static void setU(irr::video::IMaterialRendererServices* s, const char* name, const unsigned int* v, int n)
			{
				irr::s32 id = s->getComputeShaderConstantID(name);
				if (id >= 0) s->setComputeShaderConstant(id, (const irr::u32*)v, n);
			}
		};

		// csReset (SparkParticles.hlsl)
		class SparkResetCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "IndicesPerInstance", &c->indicesPerInstance, 1);
			}
		};

		// csCompactPoint (SparkParticles.hlsl)
		class SparkCompactPointCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
			}
		};

		// csCompactQuad (SparkParticles.hlsl)
		class SparkCompactQuadCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
				setF(s, "QuadScaleAtlas", c->quadScaleAtlas, 4);
			}
		};

		// csCompactLine (SparkParticles.hlsl)
		class SparkCompactLineCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
				setF(s, "LineLength", &c->lineLength, 1);
			}
		};

		// csUpdatePreCollision (SparkParticles.hlsl); GroupSeed/Tick reached via applyModifier's RandomForce branch.
		class SparkUpdatePreCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setF(s, "DeltaTime", &c->deltaTime, 1);
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
				setU(s, "NbPreModifiers", &c->nbPreModifiers, 1);
				setU(s, "EnabledParamMask", &c->enabledParamMask, 1);
				setF(s, "Radii", c->radii, 2);
				setU(s, "GroupSeed", &c->groupSeed, 1);
				setU(s, "Tick", &c->tick, 1);
			}
		};

		// csUpdatePostCollision (SparkParticles.hlsl)
		class SparkUpdatePostCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
				setU(s, "NbPreModifiers", &c->nbPreModifiers, 1);
				setU(s, "NbModifiers", &c->nbModifiers, 1);
				setF(s, "DeltaTime", &c->deltaTime, 1);
				setF(s, "Radii", c->radii, 2);
				setU(s, "EnabledParamMask", &c->enabledParamMask, 1);
				setU(s, "GroupSeed", &c->groupSeed, 1);
				setU(s, "Tick", &c->tick, 1);
				setF(s, "CameraPosition", c->cameraPosition, 3);
			}
		};

		// csBirth (SparkParticles.hlsl)
		class SparkBirthCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "NbBorn", &c->nbBorn, 1);
				setU(s, "NbManualBirths", &c->nbManualBirths, 1);
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "GroupSeed", &c->groupSeed, 1);
				setU(s, "Tick", &c->tick, 1);
				setF(s, "LifeTimeRange", c->lifeTimeRange, 2);
				setU(s, "EnabledParamMask", &c->enabledParamMask, 1);
				setU(s, "NbEmitters", &c->nbEmitters, 1);
				setF(s, "Radii", c->radii, 2);
				setU(s, "Flags", &c->flags, 1);
				setU(s, "NbModifiers", &c->nbModifiers, 1);
			}
		};

		// csEmitRequests (SparkBirthRequests.hlsl); csResetRequests reads none of SparkTick, gets NULL.
		class SparkEmitRequestsCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "GroupSeed", &c->groupSeed, 1);
				setU(s, "Tick", &c->tick, 1);
				setU(s, "NbEmissions", &c->nbEmissions, 1);
				setF(s, "DeltaTime", &c->deltaTime, 1);
				setF(s, "Radii", c->radii, 2);
				setU(s, "RequestCapacity", &c->requestCapacity, 1);
			}
		};

		// csSortInit (SparkSort.hlsl)
		class SparkSortInitCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "SortSize", &c->sortSize, 1);
			}
		};

		// csSortStep (SparkSort.hlsl)
		class SparkSortStepCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "SortSize", &c->sortSize, 1);
				setU(s, "SortK", &c->sortK, 1);
				setU(s, "SortJ", &c->sortJ, 1);
			}
		};

		// csRecentre (SparkRecentre.hlsl); Capacity is SparkTick(b0), the rest SparkField(b1) -- same
		// by-name lookup either way.
		class SparkRecentreCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setF(s, "FieldOffset", c->fieldOffset, 3);
				setU(s, "NbDomains", &c->nbDomains, 1);
				setF(s, "FieldPreviousOffset", c->fieldPreviousOffset, 3);
			}
		};

		// csGridCount/csGridScatter (SparkCollide.hlsl); csGridClear/csGridPrefixBlock/csGridPrefixFinal
		// read no SparkCollideTick member and get NULL.
		class SparkGridSlotCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setF(s, "CellSize", &c->cellSize, 1);
			}
		};

		// csCollide (SparkCollide.hlsl)
		class SparkCollideCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setF(s, "Radii", c->radii, 2);
				setF(s, "Elasticity", &c->elasticity, 1);
				setF(s, "CellSize", &c->cellSize, 1);
			}
		};

		// csFieldClear (SparkLattice.hlsl)
		class SparkFieldClearCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
			}
		};

		// csLattice (SparkLattice.hlsl)
		class SparkLatticeCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "Flags", &c->flags, 1);
				setU(s, "EnabledParamMask", &c->enabledParamMask, 1);
				setF(s, "CameraPosition", c->cameraPosition, 3);
			}
		};

		// Fast kernels of setFastKernels (on by default), compiled per driver on first use; a failure only disables them.
		struct FastKernels
		{
			irr::s32 sortLocal;
			irr::s32 sortMerge;
			irr::s32 gridPrefixBlock;
			irr::s32 gridPrefixFinal;
			irr::u32 rendererCount;
			bool tried;
			FastKernels() : sortLocal(-1), sortMerge(-1), gridPrefixBlock(-1), gridPrefixFinal(-1), rendererCount(0), tried(false) {}
			bool ok() const { return sortLocal >= 0 && sortMerge >= 0 && gridPrefixBlock >= 0 && gridPrefixFinal >= 0; }
		};

		std::map<irr::video::IVideoDriver*, FastKernels> g_fastKernels;
		bool g_fastKernelsEnabled = true;

		const FastKernels* ensureFastKernels(irr::video::IVideoDriver* driver)
		{
			FastKernels& k = g_fastKernels[driver];
			if (!k.tried || driver->getMaterialRendererCount() < k.rendererCount)
			{
				k = FastKernels();
				k.tried = true;
				irr::video::IGPUProgrammingServices* gpu = driver->getGPUProgrammingServices();
				if (gpu)
				{
					const irr::io::path sortFile = "media/shaders/SparkSortFused.hlsl";
					k.sortLocal = gpu->addComputeShaderFromFile(sortFile, "csSortLocal", irr::video::ECST_CS_5_0, new SparkSortStepCallback());
					k.sortMerge = gpu->addComputeShaderFromFile(sortFile, "csSortLocalMerge", irr::video::ECST_CS_5_0, new SparkSortStepCallback());
					const irr::io::path scanFile = "media/shaders/SparkGridScan.hlsl";
					k.gridPrefixBlock = gpu->addComputeShaderFromFile(scanFile, "csGridPrefixBlockMulti", irr::video::ECST_CS_5_0, NULL);
					k.gridPrefixFinal = gpu->addComputeShaderFromFile(scanFile, "csGridPrefixFinalMulti", irr::video::ECST_CS_5_0, NULL);
				}
				k.rendererCount = driver->getMaterialRendererCount();
				if (!k.ok())
					SPK_LOG_ERROR("IRRGpuGroupBackend - SparkSortFused.hlsl/SparkGridScan.hlsl failed to compile, fast kernels disabled for this driver");
			}
			return k.ok() ? &k : NULL;
		}

		// csTrailLink (SparkTrailLink.hlsl)
		class SparkTrailLinkCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "NbTrailEmitters", &c->nbTrailEmitters, 1);
				setF(s, "TrailClock", &c->trailClock, 1);
			}
		};

		// csCompactTrail (SparkTrail.hlsl)
		class SparkCompactTrailCallback : public SparkKernelCallback
		{
		public :
			virtual void OnSetConstants(irr::video::IMaterialRendererServices* s, irr::s32)
			{
				const IRRGpuGroupBackend::TickConstants* c = g_currentConstants;
				if (!c) return;
				setU(s, "Capacity", &c->capacity, 1);
				setU(s, "EnabledParamMask", &c->enabledParamMask, 1);
				setF(s, "Radii", c->radii, 2);
				setF(s, "MaxPieceLength", &c->maxPieceLength, 1);
			}
		};

		// Kernels of IRRTrailRenderer groups; a failure only disables those.
		struct TrailKernels
		{
			irr::s32 link;
			irr::s32 compact;
			irr::u32 rendererCount;
			bool tried;
			TrailKernels() : link(-1), compact(-1), rendererCount(0), tried(false) {}
			bool ok() const { return link >= 0 && compact >= 0; }
		};

		std::map<irr::video::IVideoDriver*, TrailKernels> g_trailKernels;

		const TrailKernels* ensureTrailKernels(irr::video::IVideoDriver* driver)
		{
			TrailKernels& k = g_trailKernels[driver];
			if (!k.tried || driver->getMaterialRendererCount() < k.rendererCount)
			{
				k = TrailKernels();
				k.tried = true;
				if (irr::video::IGPUProgrammingServices* gpu = driver->getGPUProgrammingServices())
				{
					k.link = gpu->addComputeShaderFromFile("media/shaders/SparkTrailLink.hlsl", "csTrailLink", irr::video::ECST_CS_5_0, new SparkTrailLinkCallback());
					k.compact = gpu->addComputeShaderFromFile("media/shaders/SparkTrail.hlsl", "csCompactTrail", irr::video::ECST_CS_5_0, new SparkCompactTrailCallback());
				}
				k.rendererCount = driver->getMaterialRendererCount();
				if (!k.ok())
					SPK_LOG_ERROR("IRRGpuGroupBackend - SparkTrailLink.hlsl/SparkTrail.hlsl failed to compile, trails disabled for this driver");
			}
			return k.ok() ? &k : NULL;
		}

		struct LockScope
		{
			const IRRGpuGroupBackend::RenderLock& lock;
			LockScope(const IRRGpuGroupBackend::RenderLock& l) : lock(l) { if (lock) lock(true); }
			~LockScope() { if (lock) lock(false); }
		};

		template<typename T>
		irr::scene::ComputeBuffer<T>* makeBuffer(size_t count, irr::u32 flags)
		{
			irr::scene::ComputeBuffer<T>* b = new irr::scene::ComputeBuffer<T>();
			b->setHardwareMappingHint(irr::scene::EHM_DYNAMIC);
			b->setBufferFlags(flags);
			b->set_used((irr::u32)(count == 0 ? 1 : count));
			return b;
		}

		template<typename T>
		void dropBuffer(irr::scene::ComputeBuffer<T>*& b)
		{
			if (b) { b->drop(); b = NULL; }
		}

		// A cross-group birth is only reachable while both groups are stepped by the same System.
		bool sameSystem(const Group& group, const Group* target)
		{
			const System* own = group.getSystem().get();
			return target != NULL && own != NULL && target->getSystem().get() == own;
		}

		bool actionTargetsShareSystem(const Group& group, const Action* action, std::string& reason)
		{
			if (const ActionSet* set = dynamic_cast<const ActionSet*>(action))
			{
				for (size_t i = 0; i < set->getNbActions(); ++i)
					if (!actionTargetsShareSystem(group, set->getAction(i).get(), reason))
						return false;
				return true;
			}
			if (const SpawnParticlesAction* spawn = dynamic_cast<const SpawnParticlesAction*>(action))
			{
				if (!sameSystem(group, spawn->getTargetGroup().get()))
				{
					reason = "SpawnParticlesAction target group is in another System";
					return false;
				}
				if (!spawn->getEmitter())
				{
					reason = "SpawnParticlesAction with no base emitter";
					return false;
				}
			}
			return true;
		}

		// How many emission slots the request stream reserves per particle, and its hard ceiling: the
		// whole stream is read back every tick, so a huge group must not scale it linearly.
		const unsigned int EMISSION_SLOTS_PER_PARTICLE = 4;
		const unsigned int EMISSION_MAX_REQUESTS = 16384;

		bool groupHasCollider(const Group& group)
		{
			for (size_t i = 0; i < group.getNbModifiers(); ++i)
				if (dynamic_cast<const Collider*>(group.getModifier(i).get()))
					return true;
			return false;
		}

		bool groupHasEmissions(const Group& group)
		{
			if (group.getBirthAction() || group.getDeathAction())
				return true;
			for (size_t i = 0; i < group.getNbModifiers(); ++i)
				if (dynamic_cast<const EmitterAttacher*>(group.getModifier(i).get()))
					return true;
			return false;
		}
	}

	namespace
	{
		unsigned int latticeGroups(const LatticeField& lattice)
		{
			const unsigned int cells = lattice.getLatticeFrame().NbCells;
			return cells / LATTICE_THREADS + (cells % LATTICE_THREADS != 0 ? 1 : 0);
		}

		// The stock lattice by its type: an heir may place its particles in another way.
		bool describeFieldOf(const Group& group, GpuFieldDesc& desc, std::string& reason)
		{
			ParticleField* const field = group.getParticleField().get();
			if (IGpuField* described = dynamic_cast<IGpuField*>(field))
				return described->describeField(group, desc, reason);
			reason = "particle field " + className(field);
			if (typeid(*field) != typeid(LatticeField))
				return false;
			const LatticeField& lattice = static_cast<const LatticeField&>(*field);
			if (latticeGroups(lattice) > MAX_DISPATCH_GROUPS)
			{
				reason += " with more cells than one dispatch takes";
				return false;
			}
			IRRGpuGroupBackend::describeLattice(lattice, desc);
			return true;
		}
	}

	/////////////////////
	// GpuEligibility  //
	/////////////////////

	GpuEligibility::Result GpuEligibility::check(const Group& group, irr::video::IVideoDriver* driver)
	{
		Result r = { false, "" };
		if (const ParticleField* field = group.getParticleField().get())
		{
			GpuFieldDesc fieldDesc;
			if (!describeFieldOf(group, fieldDesc, r.reason)) return r;
			if (group.getNbModifiers() > 0) { r.reason = "modifier " + className(group.getModifier(0).get()) + " on a particle field"; return r; }
			if (field->hasBirths() && (group.getBirthAction() || group.getDeathAction())) { r.reason = "an action on a particle field"; return r; }
		}
		if (!driver || !driver->queryFeature(irr::video::EVDF_BOUND_COMPUTE_PIPELINE)) { r.reason = "driver has no bound compute pipeline"; return r; }

		const Renderer* rend = group.getRenderer().get();
		const IGpuRecordRenderer* recordRenderer = dynamic_cast<const IGpuRecordRenderer*>(rend);
		if (!recordRenderer) { r.reason = "renderer " + className(rend) + " is not an IGpuRecordRenderer"; return r; }
		GpuRecordDesc desc;
		if (!recordRenderer->describeRecords(group, desc, r.reason)) return r;
		if (!desc.sortable && group.isSortingEnabled()) { r.reason = "sorted " + className(rend); return r; }
		if (desc.compactKernel < 0 && desc.kind > GPU_RECORD_TRAIL) { r.reason = className(rend) + " names neither a known record kind nor a compaction kernel"; return r; }
		if (desc.kind == GPU_RECORD_TRAIL && group.getParticleField()) { r.reason = "trails on a particle field"; return r; }
		if (desc.kind == GPU_RECORD_TRAIL && !ensureTrailKernels(driver)) { r.reason = "the trail kernels did not compile"; return r; }

		if (!GpuDescriptorSet::isSupportedAction(group.getBirthAction().get())) { r.reason = "birth action " + className(group.getBirthAction().get()); return r; }
		if (!GpuDescriptorSet::isSupportedAction(group.getDeathAction().get())) { r.reason = "death action " + className(group.getDeathAction().get()); return r; }
		if (!actionTargetsShareSystem(group, group.getBirthAction().get(), r.reason)) return r;
		if (!actionTargetsShareSystem(group, group.getDeathAction().get(), r.reason)) return r;

		for (size_t i = 0; i < group.getNbEmitters(); ++i)
		{
			const Emitter* e = group.getEmitter(i).get();
			if (!GpuDescriptorSet::isSupportedEmitter(e)) { r.reason = "emitter " + className(e); return r; }
			if (e->getZone() && !GpuDescriptorSet::isSupportedZone(e->getZone().get())) { r.reason = "zone " + className(e->getZone().get()); return r; }
		}

		unsigned int datasetModifiers = 0;
		unsigned int attachers = 0;
		unsigned int colliders = 0;
		for (size_t i = 0; i < group.getNbModifiers(); ++i)
		{
			const Modifier* m = group.getModifier(i).get();
			// The grid pass carries one elasticity, and a second Collider would have to re-run it.
			if (dynamic_cast<const Collider*>(m) && ++colliders > 1) { r.reason = "more than 1 Collider"; return r; }
			if (const EmitterAttacher* att = dynamic_cast<const EmitterAttacher*>(m))
			{
				// One flow accumulator per particle (GpuParticle.flags.z), so one attacher per group.
				if (++attachers > 1) { r.reason = "more than 1 EmitterAttacher"; return r; }
				if (!GpuDescriptorSet::isSupportedAttacher(att, r.reason)) return r;
				if (!sameSystem(group, att->getTargetGroup().get())) { r.reason = "EmitterAttacher target group is in another System"; return r; }
				continue;
			}
			if (!GpuDescriptorSet::isSupportedModifier(m)) { r.reason = "modifier " + className(m); return r; }
			if (keepsParticleData(m) && ++datasetModifiers > 2) { r.reason = "more than 2 RandomForce or DomainForce"; return r; }
			const ZonedModifier* zm = dynamic_cast<const ZonedModifier*>(m);
			if (zm && zm->getZone() && !GpuDescriptorSet::isSupportedZone(zm->getZone().get())) { r.reason = "zone " + className(zm->getZone().get()); return r; }
		}

		if (group.getColorInterpolator() && !GpuDescriptorSet::isSupportedInterpolator(group.getColorInterpolator().get())) { r.reason = "color interpolator"; return r; }
		for (size_t p = 0; p < 5; ++p)
		{
			const FloatInterpolator* fi = group.getParamInterpolator((Param)p).get();
			if (fi && !GpuDescriptorSet::isSupportedInterpolator(fi)) { r.reason = "param interpolator"; return r; }
		}

		r.ok = true;
		return r;
	}

	/////////////////////////
	// IRRGpuGroupBackend  //
	/////////////////////////

	IRRGpuGroupBackend::IRRGpuGroupBackend(irr::video::IVideoDriver* driver, RenderLock renderLock) :
		driver(driver),
		renderLock(renderLock),
		attached(NULL),
		discarding(false),
		capacity(0),
		tick(0),
		lastStructureRevision(0),
		lastEmitterRevision(0),
		groupSeed(0),
		hasInterpData(false),
		hasModData(false),
		countReadbackPending(false),
		shadowReadbackPending(false),
		particles(NULL), interp(NULL), modData(NULL), deadStack(NULL), counters(NULL), instances(NULL), indirectArgs(NULL),
		sortKeys(NULL), instancesSorted(NULL), domainBuffer(NULL), forceDomainBuffer(NULL), sortSize(0),
		emitterBuffer(NULL), zoneBuffer(NULL), modifierBuffer(NULL), interpolatorBuffer(NULL),
		graphKeyBuffer(NULL), bornPrefixBuffer(NULL), manualBirthBuffer(NULL),
		emissionBuffer(NULL), emissionRequests(NULL), emissionCounter(NULL),
		cellCounts(NULL), cellStarts(NULL), cellList(NULL), gridBlockSums(NULL),
		trailLinks(NULL), trailNext(NULL), trailHeads(NULL), trailRowBuffer(NULL), trailEmitterBuffer(NULL),
		emissionCapacity(0), emissionReadbackPending(false), emissionShadowReady(false), hostCopiesReleased(false), aabbValid(false), countStaleTicks(0)
	{
		std::memset(countShadow, 0, sizeof(countShadow));
		std::memset(emissionCountShadow, 0, sizeof(emissionCountShadow));
		std::memset(&constants, 0, sizeof(constants));
	}

	IRRGpuGroupBackend::~IRRGpuGroupBackend()
	{
		// Teardown can run on any thread holding its own locks : never block on the render lock here
		discarding = true;
		if (attached)
			attached->setGpuBackend(NULL);
		releaseBuffers();
	}

	const IRRGpuGroupBackend::TickConstants* IRRGpuGroupBackend::getCurrentTick()
	{
		return g_currentConstants;
	}

	bool IRRGpuGroupBackend::debugReadRecords(std::vector<unsigned char>& out) const
	{
		if (!attached || !instances || !counters) return false;
		LockScope scope(renderLock);
		counters->downloadFromGPU();
		const unsigned int count = ((const unsigned int*)counters->getBufferPointer())[0];
		irr::scene::ComputeBuffer<unsigned int>* stream = attached->isSortingEnabled() ? instancesSorted : instances;
		stream->downloadFromGPU();
		const unsigned int maxRecords = capacity * records.recordsPerParticle;
		const size_t bytes = (size_t)(count < maxRecords ? count : maxRecords) * records.stride;
		out.assign((const unsigned char*)stream->getBufferPointer(), (const unsigned char*)stream->getBufferPointer() + bytes);
		return true;
	}

	bool IRRGpuGroupBackend::debugReadInstances(std::vector<PartiCleVertice>& out) const
	{
		std::vector<unsigned char> bytes;
		if (records.stride != sizeof(PartiCleVertice) || !debugReadRecords(bytes)) return false;
		const PartiCleVertice* first = (const PartiCleVertice*)bytes.data();
		out.assign(first, first + bytes.size() / sizeof(PartiCleVertice));
		return true;
	}

	bool IRRGpuGroupBackend::debugReadGrid(std::vector<unsigned int>& starts, std::vector<unsigned int>& cursors) const
	{
		if (!attached || !cellStarts || !cellCounts) return false;
		LockScope scope(renderLock);
		cellStarts->downloadFromGPU();
		cellCounts->downloadFromGPU();
		const unsigned int* s = (const unsigned int*)cellStarts->getBufferPointer();
		const unsigned int* c = (const unsigned int*)cellCounts->getBufferPointer();
		if (!s || !c) return false;
		starts.assign(s, s + GPU_GRID_CELLS);
		cursors.assign(c, c + GPU_GRID_CELLS);
		return true;
	}

	size_t IRRGpuGroupBackend::debugHostBytes() const
	{
		size_t bytes = shadowParticles.size() * sizeof(GpuParticle) + shadowInterp.size() * sizeof(GpuInterpSlots) + shadowModData.size() * sizeof(GpuModifierData);
		if (particles && !particles->isHostCopyReleased()) bytes += particles->getBufferSize();
		if (interp && !interp->isHostCopyReleased()) bytes += interp->getBufferSize();
		if (modData && !modData->isHostCopyReleased()) bytes += modData->getBufferSize();
		if (deadStack && !deadStack->isHostCopyReleased()) bytes += deadStack->getBufferSize();
		if (instances && !instances->isHostCopyReleased()) bytes += instances->getBufferSize();
		if (instancesSorted && !instancesSorted->isHostCopyReleased()) bytes += instancesSorted->getBufferSize();
		if (sortKeys && !sortKeys->isHostCopyReleased()) bytes += sortKeys->getBufferSize();
		return bytes;
	}

	std::string IRRGpuGroupBackend::debugHostState() const
	{
		std::ostringstream s;
		s << "released=" << hostCopiesReleased << " tick=" << tick << " attached=" << (attached != NULL);
		if (particles)
			s << " particles{hw=" << (particles->getHardwareBuffer() != NULL) << " count=" << particles->getStructureCount()
			  << " hostReleased=" << particles->isHostCopyReleased() << " ptr=" << (particles->getBufferPointer() != NULL) << "}";
		return s.str();
	}

	void IRRGpuGroupBackend::setDefaultRenderLock(const RenderLock& lock)
	{
		g_defaultRenderLock = lock;
	}

	const IRRGpuGroupBackend::RenderLock& IRRGpuGroupBackend::getDefaultRenderLock()
	{
		return g_defaultRenderLock;
	}

	void IRRGpuGroupBackend::setFastKernels(bool enable)
	{
		g_fastKernelsEnabled = enable;
	}

	bool IRRGpuGroupBackend::getFastKernels()
	{
		return g_fastKernelsEnabled;
	}

	bool IRRGpuGroupBackend::ensureKernels(irr::video::IVideoDriver* driver)
	{
		if (!driver) return false;
		Kernels& k = g_kernels[driver];
		if (k.tried && driver->getMaterialRendererCount() >= k.rendererCount)
			return k.ok();
		k = Kernels();
		k.tried = true;
		k.rendererCount = driver->getMaterialRendererCount();
		if (!driver->queryFeature(irr::video::EVDF_BOUND_COMPUTE_PIPELINE))
			return false;
		irr::video::IGPUProgrammingServices* gpu = driver->getGPUProgrammingServices();
		const irr::io::path file = "media/shaders/SparkParticles.hlsl";
		k.reset = gpu->addComputeShaderFromFile(file, "csReset", irr::video::ECST_CS_5_0, new SparkResetCallback());
		k.updatePre = gpu->addComputeShaderFromFile(file, "csUpdatePreCollision", irr::video::ECST_CS_5_0, new SparkUpdatePreCallback());
		k.updatePost = gpu->addComputeShaderFromFile(file, "csUpdatePostCollision", irr::video::ECST_CS_5_0, new SparkUpdatePostCallback());
		k.birth = gpu->addComputeShaderFromFile(file, "csBirth", irr::video::ECST_CS_5_0, new SparkBirthCallback());
		k.compactQuad = gpu->addComputeShaderFromFile(file, "csCompactQuad", irr::video::ECST_CS_5_0, new SparkCompactQuadCallback());
		k.compactPoint = gpu->addComputeShaderFromFile(file, "csCompactPoint", irr::video::ECST_CS_5_0, new SparkCompactPointCallback());
		k.compactLine = gpu->addComputeShaderFromFile(file, "csCompactLine", irr::video::ECST_CS_5_0, new SparkCompactLineCallback());
		k.finalizeArgs = gpu->addComputeShaderFromFile(file, "csFinalizeArgs", irr::video::ECST_CS_5_0, NULL); // reads no SparkTick member
		const irr::io::path birthFile = "media/shaders/SparkBirthRequests.hlsl";
		k.resetRequests = gpu->addComputeShaderFromFile(birthFile, "csResetRequests", irr::video::ECST_CS_5_0, NULL); // reads no SparkTick member
		k.emitRequests = gpu->addComputeShaderFromFile(birthFile, "csEmitRequests", irr::video::ECST_CS_5_0, new SparkEmitRequestsCallback());
		const irr::io::path sortFile = "media/shaders/SparkSort.hlsl";
		k.sortInit = gpu->addComputeShaderFromFile(sortFile, "csSortInit", irr::video::ECST_CS_5_0, new SparkSortInitCallback());
		k.sortStep = gpu->addComputeShaderFromFile(sortFile, "csSortStep", irr::video::ECST_CS_5_0, new SparkSortStepCallback());
		k.sortScatter = gpu->addComputeShaderFromFile("media/shaders/SparkSortScatter.hlsl", "csSortScatter", irr::video::ECST_CS_5_0, NULL); // no SparkTick cbuffer at all
		k.recentre = gpu->addComputeShaderFromFile("media/shaders/SparkRecentre.hlsl", "csRecentre", irr::video::ECST_CS_5_0, new SparkRecentreCallback());
		const irr::io::path collideFile = "media/shaders/SparkCollide.hlsl";
		k.gridClear = gpu->addComputeShaderFromFile(collideFile, "csGridClear", irr::video::ECST_CS_5_0, NULL); // reads no SparkCollideTick member
		k.gridCount = gpu->addComputeShaderFromFile(collideFile, "csGridCount", irr::video::ECST_CS_5_0, new SparkGridSlotCallback());
		k.gridPrefixBlock = gpu->addComputeShaderFromFile(collideFile, "csGridPrefixBlock", irr::video::ECST_CS_5_0, NULL); // reads no SparkCollideTick member
		k.gridPrefixFinal = gpu->addComputeShaderFromFile(collideFile, "csGridPrefixFinal", irr::video::ECST_CS_5_0, NULL); // reads no SparkCollideTick member
		k.gridScatter = gpu->addComputeShaderFromFile(collideFile, "csGridScatter", irr::video::ECST_CS_5_0, new SparkGridSlotCallback());
		k.collide = gpu->addComputeShaderFromFile(collideFile, "csCollide", irr::video::ECST_CS_5_0, new SparkCollideCallback());
		const irr::io::path fieldFile = "media/shaders/SparkLattice.hlsl";
		k.fieldClear = gpu->addComputeShaderFromFile(fieldFile, "csFieldClear", irr::video::ECST_CS_5_0, new SparkFieldClearCallback());
		k.lattice = gpu->addComputeShaderFromFile(fieldFile, "csLattice", irr::video::ECST_CS_5_0, new SparkLatticeCallback());
		k.rendererCount = driver->getMaterialRendererCount();
		if (!k.ok())
			SPK_LOG_ERROR("IRRGpuGroupBackend - SparkParticles.hlsl failed to compile, GPU simulation disabled for this driver");
		if (k.ok() && g_fastKernelsEnabled)
			ensureFastKernels(driver); // now, not at the first dispatch
		if (k.ok())
			ensureTrailKernels(driver);
		return k.ok();
	}

	void IRRGpuGroupBackend::releaseBuffers()
	{
		dropBuffer(particles); dropBuffer(interp); dropBuffer(modData); dropBuffer(deadStack); dropBuffer(counters);
		dropBuffer(instances); dropBuffer(indirectArgs);
		dropBuffer(sortKeys); dropBuffer(instancesSorted); dropBuffer(domainBuffer); dropBuffer(forceDomainBuffer);
		dropBuffer(emitterBuffer); dropBuffer(zoneBuffer); dropBuffer(modifierBuffer); dropBuffer(interpolatorBuffer);
		dropBuffer(graphKeyBuffer); dropBuffer(bornPrefixBuffer); dropBuffer(manualBirthBuffer);
		dropBuffer(emissionBuffer); dropBuffer(emissionRequests); dropBuffer(emissionCounter);
		dropBuffer(cellCounts); dropBuffer(cellStarts); dropBuffer(cellList); dropBuffer(gridBlockSums);
		dropBuffer(trailLinks); dropBuffer(trailNext); dropBuffer(trailHeads); dropBuffer(trailRowBuffer); dropBuffer(trailEmitterBuffer);
		emissionCapacity = 0;
		emissionTargets.clear();
		fieldDesc = GpuFieldDesc();
		countReadbackPending = shadowReadbackPending = emissionReadbackPending = emissionShadowReady = false;
	}

	template<typename T>
	void IRRGpuGroupBackend::setBufferData(irr::scene::ComputeBuffer<T>* buffer, const std::vector<T>& data)
	{
		setBufferData(buffer, data.data(), data.size());
	}

	template<typename T>
	void IRRGpuGroupBackend::setBufferData(irr::scene::ComputeBuffer<T>* buffer, const T* data, size_t nb)
	{
		const size_t n = nb == 0 ? 1 : nb;
		if (buffer->getStructureCount() != n)
			buffer->set_used((irr::u32)n);
		if (nb == 0)
		{
			T zero; std::memset(&zero, 0, sizeof(T));
			buffer->SetElement(0, zero);
		}
		else
			std::memcpy(buffer->getBufferPointer(), data, nb * sizeof(T));
		buffer->setDirty();
	}

	void IRRGpuGroupBackend::describeLattice(const LatticeField& field, GpuFieldDesc& desc)
	{
		struct Buffers
		{
			irr::scene::ComputeBuffer<LatticeLaw::LatticeFrame>* frame = NULL;
			irr::scene::ComputeBuffer<LatticeLaw::LatticeBox>* boxes = NULL;
			~Buffers() { dropBuffer(frame); dropBuffer(boxes); }
		};
		const std::shared_ptr<Buffers> buffers = std::make_shared<Buffers>();
		const LatticeField* const lattice = &field;
		desc.kernel = -1;
		desc.bind = [buffers, lattice](irr::video::IVideoDriver* driver) -> irr::s32
		{
			if (!buffers->frame)
			{
				buffers->frame = makeBuffer<LatticeLaw::LatticeFrame>(1, irr::video::EHBF_COMPUTE_STRUCTURED);
				buffers->boxes = makeBuffer<LatticeLaw::LatticeBox>(1, irr::video::EHBF_COMPUTE_STRUCTURED);
			}
			const unsigned int groups = latticeGroups(*lattice);
			if (groups > MAX_DISPATCH_GROUPS)
				return -1;
			setBufferData(buffers->frame, std::vector<LatticeLaw::LatticeFrame>(1, lattice->getLatticeFrame()));
			setBufferData(buffers->boxes, lattice->getLatticeBoxes());
			driver->bindComputeBuffer(7, buffers->frame, irr::video::EHBT_SHADER_RESOURCE);
			driver->bindComputeBuffer(8, buffers->boxes, irr::video::EHBT_SHADER_RESOURCE);
			return (irr::s32)groups;
		};
	}

	bool IRRGpuGroupBackend::dispatchField()
	{
		const Kernels& k = g_kernels[driver];
		irr::video::SMaterial mat;
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.fieldClear;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>((capacity + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1));
		driver->computeBarrierAll();
		bindCommon(driver);
		const irr::s32 groups = fieldDesc.bind ? fieldDesc.bind(driver) : -1;
		if (groups > 0)
		{
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)(fieldDesc.kernel >= 0 ? fieldDesc.kernel : k.lattice);
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>((irr::u32)groups, 1, 1));
			driver->computeBarrierAll();
			bindCommon(driver);
		}
		return groups >= 0;
	}

	bool IRRGpuGroupBackend::datasetModifierSlot(Group& group, const Modifier* modifier, unsigned int& slot) const
	{
		unsigned int next = 0;
		for (size_t i = 0; i < group.getNbSortedModifiers(); ++i)
		{
			const Modifier* m = group.getSortedModifier(i);
			if (!keepsParticleData(m)) continue;
			if (m == modifier) { slot = next; return true; }
			++next;
		}
		return false;
	}

	bool IRRGpuGroupBackend::allocateBuffers(Group& group)
	{
		releaseBuffers();
		capacity = (unsigned int)group.getCapacity();
		if (capacity == 0) return false;

		records = GpuRecordDesc();
		const IGpuRecordRenderer* recordRenderer = dynamic_cast<const IGpuRecordRenderer*>(group.getRenderer().get());
		std::string reason;
		if (!recordRenderer || !recordRenderer->describeRecords(group, records, reason)) return false;
		if (group.getParticleField() && !describeFieldOf(group, fieldDesc, reason)) return false;
		const size_t recordWords = (size_t)capacity * records.recordsPerParticle * (records.stride / 4);

		hasInterpData = false;
		if (dynamic_cast<const ColorRandomInterpolator*>(group.getColorInterpolator().get()) || dynamic_cast<const ColorGraphInterpolator*>(group.getColorInterpolator().get()))
			hasInterpData = true;
		for (size_t p = 0; p < 5; ++p)
		{
			const FloatInterpolator* fi = group.getParamInterpolator((Param)p).get();
			if (dynamic_cast<const FloatRandomInterpolator*>(fi) || dynamic_cast<const FloatGraphInterpolator*>(fi))
				hasInterpData = true;
		}
		hasModData = false;
		for (size_t i = 0; i < group.getNbModifiers(); ++i)
			if (keepsParticleData(group.getModifier(i).get()))
				hasModData = true;

		const irr::u32 structured = irr::video::EHBF_COMPUTE_STRUCTURED;
		particles = makeBuffer<GpuParticle>(capacity, structured);
		interp = makeBuffer<GpuInterpSlots>(hasInterpData ? capacity : 1, structured);
		modData = makeBuffer<GpuModifierData>(hasModData ? capacity : 1, structured);
		deadStack = makeBuffer<unsigned int>(capacity + 1, structured);
		counters = makeBuffer<unsigned int>(8, structured);
		instances = makeBuffer<unsigned int>(recordWords, irr::video::EHBF_VERTEX_ADDITIONAL_BIND);
		indirectArgs = makeBuffer<unsigned int>(5, irr::video::EHBF_DRAW_INDIRECT_ARGS);
		{
			std::vector<unsigned int> args(5, 0);
			args[0] = records.indicesPerRecord;
			setBufferData(indirectArgs, args);
		}
		// enableSorting bumps the structure revision, which reallocates; no sort pass, no sort buffers.
		sortSize = nextPow2(capacity);
		sortKeys = makeBuffer<GpuSortKey>(group.isSortingEnabled() ? sortSize : 1, structured);
		instancesSorted = makeBuffer<unsigned int>(group.isSortingEnabled() ? recordWords : records.stride / 4, irr::video::EHBF_VERTEX_ADDITIONAL_BIND);
		domainBuffer = makeBuffer<GpuDomain>(DisplacementField::MAX_DOMAINS, structured);
		emitterBuffer = makeBuffer<GpuEmitterDesc>(1, structured);
		zoneBuffer = makeBuffer<GpuZoneDesc>(1, structured);
		modifierBuffer = makeBuffer<GpuModifierDesc>(1, structured);
		interpolatorBuffer = makeBuffer<GpuInterpolatorDesc>(6, structured);
		graphKeyBuffer = makeBuffer<GpuGraphKey>(1, structured);
		bornPrefixBuffer = makeBuffer<unsigned int>(2, structured);
		manualBirthBuffer = makeBuffer<GpuBirthRequest>(1, structured);
		emissionBuffer = makeBuffer<GpuEmissionDesc>(1, structured);
		if (groupHasCollider(group))
		{
			cellCounts = makeBuffer<unsigned int>(GPU_GRID_CELLS, structured);
			cellStarts = makeBuffer<unsigned int>(GPU_GRID_CELLS, structured);
			cellList = makeBuffer<unsigned int>(capacity, structured);
			gridBlockSums = makeBuffer<unsigned int>(GPU_GRID_BLOCKS, structured);
		}
		if (records.kind == GPU_RECORD_TRAIL)
		{
			trailLinks = makeBuffer<GpuTrailLink>(capacity, structured);
			trailNext = makeBuffer<unsigned int>(capacity, structured);
			trailHeads = makeBuffer<unsigned int>(capacity, structured);
			trailRowBuffer = makeBuffer<GpuTrailRow>(1, structured);
			trailEmitterBuffer = makeBuffer<unsigned int>(1, structured);
		}
		emissionCapacity = 0;
		if (groupHasEmissions(group))
		{
			const unsigned int wanted = capacity * EMISSION_SLOTS_PER_PARTICLE;
			emissionCapacity = wanted < EMISSION_MAX_REQUESTS ? wanted : EMISSION_MAX_REQUESTS;
			emissionRequests = makeBuffer<GpuBirthEmission>(emissionCapacity, structured);
			emissionCounter = makeBuffer<unsigned int>(4, structured);
			emissionShadow.resize(emissionCapacity);
		}
		const bool shadow = shadowActive(group);
		std::vector<GpuParticle>().swap(shadowParticles);
		std::vector<GpuInterpSlots>().swap(shadowInterp);
		std::vector<GpuModifierData>().swap(shadowModData);
		if (shadow)
		{
			shadowParticles.resize(capacity);
			shadowInterp.resize(hasInterpData ? capacity : 1);
			shadowModData.resize(hasModData ? capacity : 1);
		}
		hostCopiesReleased = false;
		aabbValid = false;
		return true;
	}

	bool IRRGpuGroupBackend::shadowActive(const Group& group) const
	{
		return group.isGpuShadowReadbackEnabled() && GpuSimulationSettings::shadowReadbackEnabled && capacity <= GpuSimulationSettings::shadowReadbackMaxCapacity;
	}

	void IRRGpuGroupBackend::releaseHostCopies()
	{
		// GPU-written buffers keep no host copy once the device buffer exists; downloadFromGPU restores one.
		if (particles) particles->releaseHostCopy();
		if (interp) interp->releaseHostCopy();
		if (modData) modData->releaseHostCopy();
		if (deadStack) deadStack->releaseHostCopy();
		if (instances) instances->releaseHostCopy();
		if (instancesSorted) instancesSorted->releaseHostCopy();
		if (sortKeys) sortKeys->releaseHostCopy();
		if (cellList) cellList->releaseHostCopy();
		if (trailLinks) trailLinks->releaseHostCopy();
		if (trailNext) trailNext->releaseHostCopy();
		if (trailHeads) trailHeads->releaseHostCopy();
		hostCopiesReleased = true;
	}

	void IRRGpuGroupBackend::packInterpSlot(Group& group, size_t i, GpuInterpSlots& slots) const
	{
		std::memset(&slots, 0, sizeof(slots));
		if (const ColorRandomInterpolator* ci = dynamic_cast<const ColorRandomInterpolator*>(group.getColorInterpolator().get()))
		{
			DataSet* ds = group.getColorInterpolatorDataSet();
			if (ds && ds->isInitialized())
			{
				slots.slot[0][0] = bitsToFloat(SPK_GET_DATA(ColorArrayData, ds, 0)[i].getARGB());
				slots.slot[0][1] = bitsToFloat(SPK_GET_DATA(ColorArrayData, ds, 1)[i].getARGB());
			}
		}
		else if (dynamic_cast<const ColorGraphInterpolator*>(group.getColorInterpolator().get()))
		{
			DataSet* ds = group.getColorInterpolatorDataSet();
			if (ds && ds->isInitialized())
				for (size_t k = 0; k < 3; ++k)
					slots.slot[0][k] = SPK_GET_DATA(FloatArrayData, ds, k)[i];
		}
		for (size_t p = 0; p < 5; ++p)
		{
			const FloatInterpolator* fi = group.getParamInterpolator((Param)p).get();
			DataSet* ds = group.getParamInterpolatorDataSet((Param)p);
			if (!fi || !ds || !ds->isInitialized()) continue;
			if (dynamic_cast<const FloatRandomInterpolator*>(fi))
			{
				slots.slot[p + 1][0] = SPK_GET_DATA(FloatArrayData, ds, 0)[i];
				slots.slot[p + 1][1] = SPK_GET_DATA(FloatArrayData, ds, 1)[i];
			}
			else if (dynamic_cast<const FloatGraphInterpolator*>(fi))
				for (size_t k = 0; k < 3; ++k)
					slots.slot[p + 1][k] = SPK_GET_DATA(FloatArrayData, ds, k)[i];
		}
	}

	void IRRGpuGroupBackend::unpackInterpSlot(Group& group, size_t i, const GpuInterpSlots& slots) const
	{
		if (dynamic_cast<const ColorRandomInterpolator*>(group.getColorInterpolator().get()))
		{
			DataSet* ds = group.getColorInterpolatorDataSet();
			if (ds && ds->isInitialized())
			{
				SPK_GET_DATA(ColorArrayData, ds, 0)[i] = colorFromARGB(floatToBits(slots.slot[0][0]));
				SPK_GET_DATA(ColorArrayData, ds, 1)[i] = colorFromARGB(floatToBits(slots.slot[0][1]));
			}
		}
		else if (dynamic_cast<const ColorGraphInterpolator*>(group.getColorInterpolator().get()))
		{
			DataSet* ds = group.getColorInterpolatorDataSet();
			if (ds && ds->isInitialized())
				for (size_t k = 0; k < 3; ++k)
					SPK_GET_DATA(FloatArrayData, ds, k)[i] = slots.slot[0][k];
		}
		for (size_t p = 0; p < 5; ++p)
		{
			const FloatInterpolator* fi = group.getParamInterpolator((Param)p).get();
			DataSet* ds = group.getParamInterpolatorDataSet((Param)p);
			if (!fi || !ds || !ds->isInitialized()) continue;
			if (dynamic_cast<const FloatRandomInterpolator*>(fi))
			{
				SPK_GET_DATA(FloatArrayData, ds, 0)[i] = slots.slot[p + 1][0];
				SPK_GET_DATA(FloatArrayData, ds, 1)[i] = slots.slot[p + 1][1];
			}
			else if (dynamic_cast<const FloatGraphInterpolator*>(fi))
				for (size_t k = 0; k < 3; ++k)
					SPK_GET_DATA(FloatArrayData, ds, k)[i] = slots.slot[p + 1][k];
		}
	}

	void IRRGpuGroupBackend::packModData(Group& group, size_t i, GpuModifierData& data) const
	{
		std::memset(&data, 0, sizeof(data));
		for (size_t m = 0; m < group.getNbModifiers(); ++m)
		{
			const Modifier* modifier = group.getModifier(m).get();
			unsigned int slot = 0;
			if (!datasetModifierSlot(group, modifier, slot) || slot > 1) continue;
			DataSet* ds = group.getModifierDataSet(group.getModifier(m));
			if (!ds || !ds->isInitialized()) continue;
			float* dst = slot == 0 ? data.a : data.b;
			if (dynamic_cast<const DomainForce*>(modifier))
			{
				dst[0] = SPK_GET_DATA(FloatArrayData, ds, 0)[i];
				continue;
			}
			const Vector3D& f = SPK_GET_DATA(Vector3DArrayData, ds, 0)[i];
			dst[0] = f.x; dst[1] = f.y; dst[2] = f.z;
			dst[3] = SPK_GET_DATA(FloatArrayData, ds, 1)[i];
		}
	}

	void IRRGpuGroupBackend::unpackModData(Group& group, size_t i, const GpuModifierData& data) const
	{
		for (size_t m = 0; m < group.getNbModifiers(); ++m)
		{
			const Modifier* modifier = group.getModifier(m).get();
			unsigned int slot = 0;
			if (!datasetModifierSlot(group, modifier, slot) || slot > 1) continue;
			DataSet* ds = group.getModifierDataSet(group.getModifier(m));
			if (!ds || !ds->isInitialized()) continue;
			const float* src = slot == 0 ? data.a : data.b;
			if (dynamic_cast<const DomainForce*>(modifier))
			{
				SPK_GET_DATA(FloatArrayData, ds, 0)[i] = src[0];
				continue;
			}
			SPK_GET_DATA(Vector3DArrayData, ds, 0)[i].set(src[0], src[1], src[2]);
			SPK_GET_DATA(FloatArrayData, ds, 1)[i] = src[3];
		}
	}

	bool IRRGpuGroupBackend::uploadFromGroup(Group& group)
	{
		GroupParticleView v = group.acquireParticleView();
		if (v.capacity != capacity && !allocateBuffers(group))
			return false;

		// Packed straight into each buffer's host copy, which is dropped again after the first bind.
		particles->set_used(capacity);
		deadStack->set_used(capacity + 1);
		GpuParticle* p = (GpuParticle*)particles->getBufferPointer();
		unsigned int* dead = (unsigned int*)deadStack->getBufferPointer();
		std::memset(dead, 0, (capacity + 1) * sizeof(unsigned int));
		const size_t nb = v.nbParticles < capacity ? v.nbParticles : capacity;
		for (size_t i = 0; i < capacity; ++i)
		{
			GpuParticle& g = p[i];
			std::memset(&g, 0, sizeof(g));
			g.params[0] = 1.0f; g.params[1] = 1.0f;
			g.rotSqrDistColorRng[3] = bitsToFloat(pcgHash(groupSeed ^ (unsigned int)i));
			// Random initial emission flow fraction, as each per-particle Emitter copy gets on the CPU.
			g.flags[2] = (pcgHash(groupSeed ^ ((unsigned int)i * 0x9E3779B9u) ^ 0x3C6EF372u) & 0x00FFFFFFu) / 16777216.0f;
			if (i < nb)
			{
				g.positionAge[0] = v.positions[i].x; g.positionAge[1] = v.positions[i].y; g.positionAge[2] = v.positions[i].z; g.positionAge[3] = v.ages[i];
				g.velocityLife[0] = v.velocities[i].x; g.velocityLife[1] = v.velocities[i].y; g.velocityLife[2] = v.velocities[i].z; g.velocityLife[3] = v.lifeTimes[i];
				g.oldPositionEnergy[0] = v.oldPositions[i].x; g.oldPositionEnergy[1] = v.oldPositions[i].y; g.oldPositionEnergy[2] = v.oldPositions[i].z; g.oldPositionEnergy[3] = v.energies[i];
				for (size_t k = 0; k < 4; ++k) if (v.parameters[k]) g.params[k] = v.parameters[k][i];
				g.rotSqrDistColorRng[0] = v.parameters[4] ? v.parameters[4][i] : 0.0f;
				g.rotSqrDistColorRng[1] = v.sqrDists[i];
				g.rotSqrDistColorRng[2] = bitsToFloat(v.colors[i].getARGB());
				for (size_t k = 0; k < 3; ++k) g.velocityPrevCollide[k] = g.velocityLife[k];
				g.flags[0] = 1.0f;
			}
			else
			{
				dead[1 + dead[0]] = (unsigned int)i;
				++dead[0];
			}
		}
		particles->setDirty();
		deadStack->setDirty();

		if (hasInterpData)
		{
			interp->set_used(capacity);
			GpuInterpSlots* s = (GpuInterpSlots*)interp->getBufferPointer();
			for (size_t i = 0; i < capacity; ++i)
				if (i < nb) packInterpSlot(group, i, s[i]); else std::memset(&s[i], 0, sizeof(GpuInterpSlots));
			interp->setDirty();
		}
		if (hasModData)
		{
			modData->set_used(capacity);
			GpuModifierData* m = (GpuModifierData*)modData->getBufferPointer();
			for (size_t i = 0; i < capacity; ++i)
				if (i < nb) packModData(group, i, m[i]); else std::memset(&m[i], 0, sizeof(GpuModifierData));
			modData->setDirty();
		}
		uploadTrails(group);
		std::vector<unsigned int> zero(8, 0);
		zero[1] = (unsigned int)nb;
		setBufferData(counters, zero);
		std::memset(countShadow, 0, sizeof(countShadow));
		countShadow[1] = (unsigned int)nb;
		countReadbackPending = shadowReadbackPending = false;
		hostCopiesReleased = false;
		return true;
	}

	void IRRGpuGroupBackend::unpackToGroup(Group& group, const GpuParticle* p, size_t np, const GpuInterpSlots* s, size_t ns, const GpuModifierData* m, size_t nm, std::vector<unsigned int>* moved)
	{
		GroupParticleView v = group.acquireParticleView();
		size_t j = 0;
		for (size_t i = 0; i < capacity && i < np && j < v.capacity; ++i)
		{
			const GpuParticle& g = p[i];
			if (g.flags[0] < 0.5f) continue;
			v.positions[j].set(g.positionAge[0], g.positionAge[1], g.positionAge[2]);
			v.ages[j] = g.positionAge[3];
			v.velocities[j].set(g.velocityLife[0], g.velocityLife[1], g.velocityLife[2]);
			v.lifeTimes[j] = g.velocityLife[3];
			v.oldPositions[j].set(g.oldPositionEnergy[0], g.oldPositionEnergy[1], g.oldPositionEnergy[2]);
			v.energies[j] = g.oldPositionEnergy[3];
			for (size_t k = 0; k < 4; ++k) if (v.parameters[k]) v.parameters[k][j] = g.params[k];
			if (v.parameters[4]) v.parameters[4][j] = g.rotSqrDistColorRng[0];
			v.sqrDists[j] = g.rotSqrDistColorRng[1];
			v.colors[j] = colorFromARGB(floatToBits(g.rotSqrDistColorRng[2]));
			if (hasInterpData && i < ns) unpackInterpSlot(group, j, s[i]);
			if (hasModData && i < nm) unpackModData(group, j, m[i]);
			++j;
			if (moved) (*moved)[i] = (unsigned int)j;
		}
		group.setNbParticles(j);
	}

	bool IRRGpuGroupBackend::blockingDownload(Group& group)
	{
		if (!particles) return false;
		// downloadFromGPU refills each buffer's host copy; unpack from it in place, no second copy.
		particles->downloadFromGPU();
		if (hasInterpData) interp->downloadFromGPU();
		if (hasModData) modData->downloadFromGPU();
		const GpuParticle* p = (const GpuParticle*)particles->getBufferPointer();
		const GpuInterpSlots* s = hasInterpData ? (const GpuInterpSlots*)interp->getBufferPointer() : NULL;
		const GpuModifierData* m = hasModData ? (const GpuModifierData*)modData->getBufferPointer() : NULL;
		std::vector<unsigned int> moved(trailLinks ? capacity : 0, 0);
		unpackToGroup(group, p, p ? particles->getStructureCount() : 0, s, s ? interp->getStructureCount() : 0, m, m ? modData->getStructureCount() : 0, trailLinks ? &moved : NULL);
		if (TrailData* trails = trailsOf(group))
		{
			trailLinks->downloadFromGPU();
			trailNext->downloadFromGPU();
			trailHeads->downloadFromGPU();
			const GpuTrailLink* links = (const GpuTrailLink*)trailLinks->getBufferPointer();
			const unsigned int* next = (const unsigned int*)trailNext->getBufferPointer();
			const unsigned int* heads = (const unsigned int*)trailHeads->getBufferPointer();
			if (p && links && next && heads)
				trails->takeLinks(group, links, next, heads, moved);
		}
		countReadbackPending = shadowReadbackPending = false;
		if (hostCopiesReleased)
			releaseHostCopies();
		return true;
	}

	bool IRRGpuGroupBackend::onAttach(Group& group)
	{
		if (attached) return false;
		LockScope scope(renderLock);
		if (!ensureKernels(driver)) return false;
		groupSeed = pcgHash((unsigned int)(size_t)this ^ (unsigned int)group.getCapacity() ^ 0x5bd1e995u);
		if (!allocateBuffers(group)) return false;
		attached = &group;
		tick = 0;
		refusal.clear();
		lastStructureRevision = group.getStructureRevision();
		lastEmitterRevision = group.getEmitterRevision();
		pendingBirths.clear();
		if (!uploadFromGroup(group)) { attached = NULL; releaseBuffers(); return false; }
		return true;
	}

	void IRRGpuGroupBackend::onDetach(Group& group)
	{
		if (attached != &group) return;
		if (!discarding)
		{
			LockScope scope(renderLock);
			blockingDownload(group);
		}
		attached = NULL;
		releaseBuffers();
	}

	void IRRGpuGroupBackend::onGroupDestroyed(Group& group)
	{
		if (attached == &group)
		{
			attached = NULL;
			releaseBuffers();
		}
	}

	void IRRGpuGroupBackend::syncFromGpu(Group& group)
	{
		if (attached != &group) return;
		LockScope scope(renderLock);
		blockingDownload(group);
	}

	void IRRGpuGroupBackend::pushManualBirths(Group& group)
	{
		const std::deque<Group::CreationData>& buffer = group.getCreationBuffer();
		for (std::deque<Group::CreationData>::const_iterator it = buffer.begin(); it != buffer.end(); ++it)
		{
			PendingBirth b;
			b.position = it->position; b.velocity = it->velocity; b.zone = it->zone; b.emitter = it->emitter; b.full = it->full; b.nb = it->nb;
			pendingBirths.push_back(b);
		}
	}

	TrailData* IRRGpuGroupBackend::trailsOf(Group& group) const
	{
		return trailLinks && dynamic_cast<IRRTrailRenderer*>(group.getRenderer().get()) ? IRRTrailRenderer::getTrails(group.getRendererDataSet()) : NULL;
	}

	void IRRGpuGroupBackend::uploadTrails(Group& group)
	{
		if (!trailLinks) return;
		TrailData* trails = trailsOf(group);
		// Links of particles in another order would join strangers.
		if (trails && !trails->linksMatch)
			trails->dropLinks();
		const TrailData none(trails ? 0 : capacity);
		const TrailData& from = trails ? *trails : none;
		setBufferData(trailLinks, from.links);
		setBufferData(trailNext, from.nextOf);
		setBufferData(trailHeads, from.heads);
	}

	void IRRGpuGroupBackend::compileTrailBirths(Group& group, std::vector<Vector3D>& lastPoints)
	{
		TrailData* trails = trailsOf(group);
		if (!trails)
			return;
		// From now on only a download knows which slot is whose.
		trails->linksMatch = false;
		const size_t firstStopped = trails->getFirstStopped();
		lastPoints.resize(trails->birthRows.size() - firstStopped);
		forEachRange(lastPoints.size(), [&](size_t, size_t first, size_t last)
		{
			for (size_t i = first; i < last; ++i)
			{
				const float* p = trails->rows[trails->birthRows[firstStopped + i] - 1].position;
				lastPoints[i] = Vector3D(p[0], p[1], p[2]);
			}
		});
		setBufferData(trailRowBuffer, trails->rows);
		setBufferData(trailEmitterBuffer, trails->birthRows);
	}

	bool IRRGpuGroupBackend::compileDescriptors(Group& group, const GroupBirthPlan& births, unsigned int& nbManual)
	{
		descriptors.clear();
		descriptors.reserveBearing(births.nbEmitters);
		std::vector<Vector3D> lastPoints;
		if (records.kind == GPU_RECORD_TRAIL)
			compileTrailBirths(group, lastPoints);

		for (size_t i = 0; i < group.getNbSortedModifiers(); ++i)
		{
			const Modifier* m = group.getSortedModifier(i);
			if (!m->isActive()) continue;
			unsigned int slot = 0;
			const bool hasSlot = datasetModifierSlot(group, m, slot);
			if (!descriptors.addModifier(m, hasSlot ? slot : ~0u, group))
				return false;
		}
		if (!descriptors.setColorInterpolator(group.getColorInterpolator().get())) return false;
		for (size_t p = 0; p < 5; ++p)
			if (!descriptors.setParamInterpolator((Param)p, group.getParamInterpolator((Param)p).get())) return false;

		// Cross-group births: the attacher comes from the modifier list, the actions from the group.
		for (size_t i = 0; i < group.getNbModifiers(); ++i)
		{
			const EmitterAttacher* att = dynamic_cast<const EmitterAttacher*>(group.getModifier(i).get());
			if (att && att->isActive() && !descriptors.addAttacher(att))
				return false;
		}
		if (!descriptors.addBirthAction(group.getBirthAction().get())) return false;
		if (!descriptors.addDeathAction(group.getDeathAction().get())) return false;

		// Manual births: this tick's buffered requests plus anything pushed by flushBufferedParticles.
		if (births.nbManualBorn > 0)
			pushManualBirths(group);
		std::vector<GpuBirthRequest> requests;
		for (size_t i = 0; i < pendingBirths.size(); ++i)
		{
			const PendingBirth& b = pendingBirths[i];
			unsigned int e = b.emitter ? descriptors.addEmitter(b.emitter.get()) : ~0u;
			unsigned int z = b.zone ? descriptors.addZone(b.zone.get()) : ~0u;
			const unsigned int tag = (b.emitter || b.zone) ? GpuDescriptorSet::encodeSourceTag(e, z, b.full) : 0xFFFFFFFFu;
			for (unsigned int n = 0; n < b.nb && requests.size() < capacity; ++n)
			{
				GpuBirthRequest r;
				GpuDescriptorSet::encodeBirthRequest(r, b.position, b.velocity, 0.0f, tag);
				requests.push_back(r);
			}
		}
		pendingBirths.clear();
		nbManual = (unsigned int)requests.size();
		descriptors.setBearing(births.emitters, lastPoints);

		setBufferData(emitterBuffer, descriptors.emitters);
		setBufferData(zoneBuffer, descriptors.zones);
		setBufferData(modifierBuffer, descriptors.modifiers);
		if (!descriptors.forceDomains.empty() && !forceDomainBuffer)
			forceDomainBuffer = makeBuffer<GpuForceDomain>(1, irr::video::EHBF_COMPUTE_STRUCTURED);
		if (forceDomainBuffer)
			setBufferData(forceDomainBuffer, descriptors.forceDomains);
		setBufferData(interpolatorBuffer, descriptors.interpolators);
		setBufferData(graphKeyBuffer, descriptors.graphKeys);
		const unsigned int none = 0;
		setBufferData(bornPrefixBuffer, births.nbEmitters ? births.firstBirth : &none, births.nbEmitters + 1);
		setBufferData(manualBirthBuffer, requests);
		setBufferData(emissionBuffer, descriptors.emissions);
		return true;
	}

	void IRRGpuGroupBackend::fillConstants(Group& group, float deltaTime, const GroupBirthPlan& births, unsigned int nbManual)
	{
		const IRRQuadRenderer* quad = dynamic_cast<const IRRQuadRenderer*>(group.getRenderer().get());
		TickConstants& c = constants;
		c.deltaTime = deltaTime;
		c.capacity = capacity;
		c.tick = tick;
		c.nbBorn = births.nbEmitters ? births.firstBirth[births.nbEmitters] : 0;
		c.nbEmitters = (unsigned int)births.nbEmitters;
		c.nbModifiers = (unsigned int)descriptors.modifiers.size();
		c.flags = 0;
		if (group.isImmortal()) c.flags |= FLAG_IMMORTAL;
		if (group.isStill()) c.flags |= FLAG_STILL;
		if (group.isDistanceComputationEnabled()) c.flags |= FLAG_DISTANCE;
		if (hasInterpData) c.flags |= FLAG_HAS_INTERP;
		if (quad && quad->getTexturingMode() == TEXTURE_MODE_2D && group.isEnabled(PARAM_TEXTURE_INDEX)) c.flags |= FLAG_ATLAS;
		if (hasModData) c.flags |= FLAG_HAS_MODDATA;
		if (group.isSortingEnabled()) c.flags |= FLAG_SORTING;
		c.groupSeed = groupSeed;
		c.lifeTimeRange[0] = group.getMinLifeTime(); c.lifeTimeRange[1] = group.getMaxLifeTime();
		c.radii[0] = group.getGraphicalRadius(); c.radii[1] = group.getPhysicalRadius();
		const Vector3D cam = group.getSystem() ? group.getSystem()->getCameraPosition() : Vector3D();
		c.cameraPosition[0] = cam.x; c.cameraPosition[1] = cam.y; c.cameraPosition[2] = cam.z;
		c.quadScaleAtlas[0] = quad ? quad->getScaleX() : 1.0f;
		c.quadScaleAtlas[1] = quad ? quad->getScaleY() : 1.0f;
		c.quadScaleAtlas[2] = quad ? (float)quad->getAtlasDimensionX() : 1.0f;
		c.quadScaleAtlas[3] = quad ? (float)quad->getAtlasDimensionY() : 1.0f;
		c.enabledParamMask = 0;
		for (size_t p = 0; p < 5; ++p) if (group.isEnabled((Param)p)) c.enabledParamMask |= 1u << p;
		c.nbManualBirths = nbManual;
		c.indicesPerInstance = records.indicesPerRecord;
		const IRRTrailRenderer* trail = dynamic_cast<const IRRTrailRenderer*>(group.getRenderer().get());
		const TrailData* trails = trailsOf(group);
		c.trailClock = trails ? trails->getClock() : 0.0f;
		c.maxPieceLength = trail ? trail->getMaxPieceLength() : 0.0f;
		c.nbTrailEmitters = trail ? c.nbEmitters : 0;
		const IRRLineRenderer* line = dynamic_cast<const IRRLineRenderer*>(group.getRenderer().get());
		c.lineLength = line ? line->getLength() : 1.0f;
		c.sortSize = sortSize;
		c.sortK = c.sortJ = 0;
		c.nbEmissions = (unsigned int)descriptors.emissions.size();
		c.requestCapacity = emissionCapacity;
		c.nbPreModifiers = descriptors.nbPreCollisionModifiers;
		c.elasticity = descriptors.collider.v0[0];
		// One cell must span the widest colliding pair, or a neighbour ends up more than one cell away.
		const float maxRadius = group.getPhysicalRadius() * descriptors.maxParamScale;
		c.cellSize = maxRadius > 1e-6f ? 2.0f * maxRadius : 1.0f;
	}

	void IRRGpuGroupBackend::bindCollide()
	{
		// Own register layout (u0-u4), so the tick's 8 UAV slots are not exceeded.
		driver->unbindComputeResources();
		driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(1, cellCounts, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(2, cellStarts, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(3, cellList, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(4, gridBlockSums, irr::video::EHBT_COMPUTE);
	}

	void IRRGpuGroupBackend::dispatchCollide(irr::s32 clearKernel, irr::s32 countKernel, irr::s32 prefixBlockKernel,
		irr::s32 prefixFinalKernel, irr::s32 scatterKernel, irr::s32 collideKernel, bool multiGroupScan)
	{
		if (!cellCounts) return;
		const irr::core::vector3d<irr::u32> perCell(GPU_GRID_CELLS / UPDATE_THREADS, 1, 1);
		const irr::core::vector3d<irr::u32> perSlot((capacity + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1);
		const irr::core::vector3d<irr::u32> one(1, 1, 1);
		const irr::core::vector3d<irr::u32> scan = multiGroupScan ? irr::core::vector3d<irr::u32>(GPU_GRID_BLOCKS, 1, 1) : one;
		const irr::s32 kernels[6] = { clearKernel, countKernel, prefixBlockKernel, prefixFinalKernel, scatterKernel, collideKernel };
		const irr::core::vector3d<irr::u32> groups[6] = { perCell, perSlot, scan, scan, perSlot, perSlot };

		irr::video::SMaterial mat;
		for (int i = 0; i < 6; ++i)
		{
			bindCollide();
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)kernels[i];
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(groups[i]);
			driver->computeBarrierAll();
		}
		driver->unbindComputeResources();
	}

	void IRRGpuGroupBackend::bindCommon(irr::video::IVideoDriver* driver)
	{
		driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(1, interp, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(2, modData, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(3, deadStack, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(4, instances, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(5, counters, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(6, indirectArgs, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(7, sortKeys, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(0, emitterBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(1, zoneBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(2, modifierBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(3, interpolatorBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(4, graphKeyBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(5, bornPrefixBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(6, manualBirthBuffer, irr::video::EHBT_SHADER_RESOURCE);
		if (forceDomainBuffer)
			driver->bindComputeBuffer(11, forceDomainBuffer, irr::video::EHBT_SHADER_RESOURCE);
	}

	void IRRGpuGroupBackend::bindTrails()
	{
		driver->bindComputeBuffer(7, trailLinks, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(8, trailNext, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(9, trailHeads, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(10, trailRowBuffer, irr::video::EHBT_SHADER_RESOURCE);
	}

	void IRRGpuGroupBackend::dispatchEmissions(irr::s32 resetKernel, irr::s32 emitKernel)
	{
		// Own register layout (u0-u2, t0/t1/t7), so the tick's 8 UAV slots are not exceeded.
		driver->unbindComputeResources();
		driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(1, emissionRequests, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(2, emissionCounter, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(0, emitterBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(1, zoneBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(2, emissionBuffer, irr::video::EHBT_SHADER_RESOURCE);

		irr::video::SMaterial mat;
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)resetKernel;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>(1, 1, 1));
		driver->computeBarrierAll();

		driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(1, emissionRequests, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(2, emissionCounter, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(0, emitterBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(1, zoneBuffer, irr::video::EHBT_SHADER_RESOURCE);
		driver->bindComputeBuffer(2, emissionBuffer, irr::video::EHBT_SHADER_RESOURCE);
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)emitKernel;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>((capacity + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1));
		driver->computeBarrierAll();
		driver->unbindComputeResources();
	}

	void IRRGpuGroupBackend::deliverEmissions(Group& group)
	{
		if (emissionTargets.empty())
			return;

		unsigned int count = emissionCountShadow[0];
		if (count > emissionCapacity)
			count = emissionCapacity;
		for (unsigned int i = 0; i < count; ++i)
		{
			const GpuBirthEmission& e = emissionShadow[i];
			const size_t slot = (size_t)e.posSlot[3];
			if (slot >= emissionTargets.size())
				continue;
			Group* target = emissionTargets[slot];
			// Self-targeting is dropped: Group::updateParticles empties its own creation buffer
			// right after this backend returns, so the birth would be lost rather than deferred.
			if (!target || target == &group)
				continue;
			// Buffered either way: a GPU-resident target turns its creation buffer into manual
			// birth requests in pushManualBirths, a CPU one runs its own initParticle path.
			target->addParticles(1, Vector3D(e.posSlot[0], e.posSlot[1], e.posSlot[2]),
				Vector3D(e.velPad[0], e.velPad[1], e.velPad[2]));
		}
		emissionCountShadow[0] = 0;
	}

	void IRRGpuGroupBackend::collectEmissions()
	{
		if (!emissionReadbackPending)
			return;
		// Births are discrete events, not a resampled count: wait rather than drop a tick's requests.
		const irr::u32 doneSlot = (tick + 1) & 1;
		emissionShadowReady = driver->tryReadComputeBuffer(emissionCounter, doneSlot, emissionCountShadow, sizeof(emissionCountShadow), true)
			&& emissionCountShadow[0] > 0
			&& driver->tryReadComputeBuffer(emissionRequests, doneSlot, &emissionShadow[0], emissionCapacity * sizeof(GpuBirthEmission), true);
		emissionReadbackPending = false;
	}

	void IRRGpuGroupBackend::displacePendingBirths(Group& group, const DisplacementField& field)
	{
		if (attached != &group) return;
		for (size_t i = 0; i < pendingBirths.size(); ++i)
			if (!pendingBirths[i].zone)
				pendingBirths[i].position += field.evaluate(pendingBirths[i].position);

		// Requests are read now, not at delivery, so they move with the field they would otherwise miss.
		if (emissionReadbackPending)
		{
			LockScope scope(renderLock);
			collectEmissions();
		}
		if (!emissionShadowReady) return;
		const unsigned int count = emissionCountShadow[0] < emissionCapacity ? emissionCountShadow[0] : emissionCapacity;
		for (unsigned int i = 0; i < count; ++i)
		{
			float* p = emissionShadow[i].posSlot;
			const Vector3D d = field.evaluate(Vector3D(p[0], p[1], p[2]));
			p[0] += d.x; p[1] += d.y; p[2] += d.z;
		}
	}

	bool IRRGpuGroupBackend::update(Group& group, float deltaTime, const GroupBirthPlan& births, bool& alive)
	{
		if (attached != &group || !particles) return false;
		LockScope scope(renderLock);
		if (!ensureKernels(driver)) return false;
		const Kernels& k = g_kernels[driver];

		if (group.getStructureRevision() != lastStructureRevision)
		{
			GpuEligibility::Result r = GpuEligibility::check(group, driver);
			if (!r.ok)
			{
				refusal = r.reason;
				SPK_LOG_WARNING("IRRGpuGroupBackend - group no longer GPU eligible: " << r.reason);
				return false;
			}
			lastStructureRevision = group.getStructureRevision();
			lastEmitterRevision = group.getEmitterRevision();
			blockingDownload(group);
			group.consumeCpuWriteFlag();
			if (!allocateBuffers(group) || !uploadFromGroup(group)) return false;
		}
		else
		{
			// The emitter table is recompiled every tick and no buffer is sized from it: only eligibility can change.
			if (group.getEmitterRevision() != lastEmitterRevision)
			{
				GpuEligibility::Result r = GpuEligibility::check(group, driver);
				if (!r.ok)
				{
					refusal = r.reason;
					SPK_LOG_WARNING("IRRGpuGroupBackend - group no longer GPU eligible: " << r.reason);
					return false;
				}
				lastEmitterRevision = group.getEmitterRevision();
			}
			if (group.consumeCpuWriteFlag() && !uploadFromGroup(group)) return false;
		}

		// Last tick's cross-group requests, delivered before this tick's own descriptors overwrite
		// the target table they were compiled against.
		collectEmissions();
		if (emissionShadowReady)
		{
			deliverEmissions(group);
			emissionShadowReady = false;
		}

		const TrailKernels* trails = records.kind == GPU_RECORD_TRAIL ? ensureTrailKernels(driver) : NULL;
		if (records.kind == GPU_RECORD_TRAIL && !trails) return false;
		unsigned int nbManual = 0;
		if (!compileDescriptors(group, births, nbManual))
			return false;
		emissionTargets = descriptors.emissionTargets;
		fillConstants(group, deltaTime, births, nbManual);
		const unsigned int nbBirths = constants.nbBorn + nbManual;

		// A still group skips the whole step on the CPU too; keep last tick's count and requests.
		if (constants.flags & FLAG_STILL)
		{
			alive = countShadow[1] > 0;
			return true;
		}

		g_currentConstants = &constants;
		irr::video::SMaterial mat;
		const irr::core::vector3d<irr::u32> one(1, 1, 1);
		const irr::core::vector3d<irr::u32> perSlot((capacity + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1);
		// A computeBarrier clears the UAV bindings on both drivers, so every kernel re-binds after one.
		bindCommon(driver);
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.reset;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(one);
		driver->computeBarrierAll();
		bindCommon(driver);

		const FastKernels* fast = g_fastKernelsEnabled ? ensureFastKernels(driver) : NULL;
		if (group.getParticleField())
		{
			if (!dispatchField())
			{
				driver->unbindComputeResources();
				g_currentConstants = NULL;
				return false;
			}
		}
		else
		{
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.updatePre;
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(perSlot);
			driver->computeBarrierAll();

			if (descriptors.hasCollider)
			{
				if (fast)
					dispatchCollide(k.gridClear, k.gridCount, fast->gridPrefixBlock, fast->gridPrefixFinal, k.gridScatter, k.collide, true);
				else
					dispatchCollide(k.gridClear, k.gridCount, k.gridPrefixBlock, k.gridPrefixFinal, k.gridScatter, k.collide);
			}

			bindCommon(driver);
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.updatePost;
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(perSlot);
			driver->computeBarrierAll();
			bindCommon(driver);

			// Before csBirth recycles a dead slot: it would zero the event marker the post pass just set.
			if (emissionCapacity > 0 && !descriptors.emissions.empty())
			{
				dispatchEmissions(k.resetRequests, k.emitRequests);
				bindCommon(driver);
			}

			if (nbBirths > 0)
			{
				mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.birth;
				driver->setMaterial(mat);
				driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>((nbBirths + BIRTH_THREADS - 1) / BIRTH_THREADS, 1, 1));
				driver->computeBarrierAll();
				bindCommon(driver);
			}
		}

		if (trails)
		{
			if (nbBirths > 0)
			{
				// Own register layout (u0-u3, t0-t1), so the tick's 8 UAV slots are not exceeded.
				driver->unbindComputeResources();
				driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
				driver->bindComputeBuffer(1, trailLinks, irr::video::EHBT_COMPUTE);
				driver->bindComputeBuffer(2, trailNext, irr::video::EHBT_COMPUTE);
				driver->bindComputeBuffer(3, trailHeads, irr::video::EHBT_COMPUTE);
				driver->bindComputeBuffer(0, trailRowBuffer, irr::video::EHBT_SHADER_RESOURCE);
				driver->bindComputeBuffer(1, trailEmitterBuffer, irr::video::EHBT_SHADER_RESOURCE);
				mat.MaterialType = (irr::video::E_MATERIAL_TYPE)trails->link;
				driver->setMaterial(mat);
				driver->dispatchComputeShaderBound(perSlot);
				driver->computeBarrierAll();
				driver->unbindComputeResources();
				bindCommon(driver);
			}
			bindTrails();
		}

		const irr::s32 compact = records.compactKernel >= 0 ? records.compactKernel : trails ? trails->compact
			: records.kind == GPU_RECORD_LINE ? k.compactLine
			: records.kind == GPU_RECORD_POINT ? k.compactPoint : k.compactQuad;
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)compact;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(perSlot);
		driver->computeBarrierAll();
		bindCommon(driver);

		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.finalizeArgs;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(one);
		driver->computeBarrierAll();
		bindCommon(driver);

		if (group.isSortingEnabled())
		{
			const irr::core::vector3d<irr::u32> perKey((sortSize + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1);
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.sortInit;
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(perKey);
			driver->computeBarrierAll();
			bindCommon(driver);
			if (fast)
			{
				// Every stage with j < 256 stays inside one 256-key tile: csSortLocal runs all of k <= 256, csSortLocalMerge each k's tail.
				const irr::s32 kernels[3] = { fast->sortLocal, k.sortStep, fast->sortMerge };
				const auto stage = [&](int kernel, unsigned int kk, unsigned int j)
				{
					mat.MaterialType = (irr::video::E_MATERIAL_TYPE)kernels[kernel];
					driver->setMaterial(mat);
					constants.sortK = kk;
					constants.sortJ = j;
					driver->dispatchComputeShaderBound(perKey);
					driver->computeBarrierAll();
					bindCommon(driver);
				};
				stage(0, 0, 0);
				for (unsigned int kk = 512; kk <= sortSize; kk <<= 1)
				{
					for (unsigned int j = kk >> 1; j >= 256; j >>= 1)
						stage(1, kk, j);
					stage(2, kk, 0);
				}
			}
			else
			{
				mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.sortStep;
				driver->setMaterial(mat);
				for (unsigned int kk = 2; kk <= sortSize; kk <<= 1)
					for (unsigned int j = kk >> 1; j > 0; j >>= 1)
					{
						constants.sortK = kk;
						constants.sortJ = j;
						driver->dispatchComputeShaderBound(perKey);
						driver->computeBarrierAll();
						bindCommon(driver);
					}
			}
			// The scatter kernel reads u4 and writes u3 (deadStack's slot, unused there): 8 UAV slots total.
			driver->bindComputeBuffer(3, instancesSorted, irr::video::EHBT_COMPUTE);
			mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.sortScatter;
			driver->setMaterial(mat);
			driver->dispatchComputeShaderBound(perSlot);
			driver->computeBarrierAll();
		}
		driver->unbindComputeResources();
		g_currentConstants = NULL;
		if (!hostCopiesReleased)
			releaseHostCopies();

		// Async readbacks, one frame late: the count always, the full shadow when enabled.
		const irr::u32 slot = tick & 1;
		const irr::u32 prevSlot = (tick + 1) & 1;
		if (countReadbackPending)
		{
			bool got = driver->tryReadComputeBuffer(counters, prevSlot, countShadow, sizeof(countShadow), false);
			// D3D11 only flushes the staging copy on a present or a blocking map; bound the staleness at 2 ticks.
			if (!got && ++countStaleTicks >= 2)
				got = driver->tryReadComputeBuffer(counters, prevSlot, countShadow, sizeof(countShadow), true);
			if (got) countStaleTicks = 0;
		}
		countReadbackPending = driver->beginComputeReadback(counters, slot);

		if (emissionCapacity > 0 && !descriptors.emissions.empty())
		{
			driver->beginComputeReadback(emissionRequests, slot);
			emissionReadbackPending = driver->beginComputeReadback(emissionCounter, slot);
		}

		const bool shadow = shadowActive(group);
		if (shadow)
		{
			if (shadowParticles.size() != capacity)
			{
				shadowParticles.resize(capacity);
				shadowInterp.resize(hasInterpData ? capacity : 1);
				shadowModData.resize(hasModData ? capacity : 1);
			}
			if (shadowReadbackPending)
			{
				bool got = driver->tryReadComputeBuffer(particles, prevSlot, &shadowParticles[0], capacity * sizeof(GpuParticle), false);
				if (got && hasInterpData) driver->tryReadComputeBuffer(interp, prevSlot, &shadowInterp[0], capacity * sizeof(GpuInterpSlots), false);
				if (got && hasModData) driver->tryReadComputeBuffer(modData, prevSlot, &shadowModData[0], capacity * sizeof(GpuModifierData), false);
				if (TrailData* trails = got ? trailsOf(group) : NULL) trails->linksMatch = false;
				if (got) unpackToGroup(group, &shadowParticles[0], shadowParticles.size(), &shadowInterp[0], shadowInterp.size(), &shadowModData[0], shadowModData.size());
			}
			shadowReadbackPending = driver->beginComputeReadback(particles, slot);
			if (hasInterpData) driver->beginComputeReadback(interp, slot);
			if (hasModData) driver->beginComputeReadback(modData, slot);
		}
		else
			shadowReadbackPending = false;

		unsigned int count = countShadow[1];
		if (count < nbBirths) count = nbBirths;
		if (!shadow) group.setNbParticles(count);
		alive = group.getParticleField() ? group.getParticleField()->isAlive() : count > 0;
		++tick;
		return true;
	}

	void IRRGpuGroupBackend::render(Group& group)
	{
		if (attached != &group || !instances || !indirectArgs) return;
		IRRRenderer* rend = dynamic_cast<IRRRenderer*>(group.getRenderer().get());
		IRRBuffer* buffer = static_cast<IRRBuffer*>(group.getRenderBuffer());
		if (!rend || !buffer) return;

		// Asked again: a point's topology and a trail's shader can be set after the attachment.
		const IGpuRecordRenderer* recordRenderer = dynamic_cast<const IGpuRecordRenderer*>(rend);
		GpuRecordDesc desc;
		std::string reason;
		if (!recordRenderer || !recordRenderer->describeRecords(group, desc, reason) || !desc.drawable) return;
		buffer->getMeshBuffer().setPrimitiveType(desc.primitive);
		IRRQuadRenderer* quad = dynamic_cast<IRRQuadRenderer*>(rend);

		irr::video::ITexture* savedTexture = rend->material.TextureLayer[0].Texture;
		if (quad && quad->getTexturingMode() == TEXTURE_MODE_NONE)
			rend->material.TextureLayer[0].Texture = NULL;
		driver->setMaterial(rend->material);
		irr::scene::IComputeBuffer* stream = group.isSortingEnabled() ? instancesSorted : instances;
		driver->drawMeshBufferInstancedIndirect(&buffer->getMeshBuffer(), stream, records.stride, indirectArgs, 0);
		rend->material.TextureLayer[0].Texture = savedTexture;
	}

	void IRRGpuGroupBackend::computeAABB(const Group& group, Vector3D& AABBMin, Vector3D& AABBMax)
	{
		// No shadow: the compaction kernels' atomic min/max, read back with the count. The readback is
		// async, so a tick whose poll was not ready keeps the last box rather than reporting an empty one.
		const float r = group.getGraphicalRadius();
		if (countShadow[0] > 0 && countShadow[2] != 0x7FFFFFFFu)
		{
			// 31-bit keys: restore the dropped mantissa bit outward so the box only ever grows.
			float lo[3], hi[3];
			for (int c = 0; c < 3; ++c)
			{
				lo[c] = orderedBitsToFloat(countShadow[2 + c] << 1);
				hi[c] = orderedBitsToFloat((countShadow[5 + c] << 1) | 1u);
			}
			aabbMinCache.set(lo[0] - r, lo[1] - r, lo[2] - r);
			aabbMaxCache.set(hi[0] + r, hi[1] + r, hi[2] + r);
			aabbValid = true;
		}
		if (!aabbValid)
		{
			AABBMin = AABBMax = Vector3D();
			return;
		}
		AABBMin.setMin(aabbMinCache);
		AABBMax.setMax(aabbMaxCache);
	}

	void IRRGpuGroupBackend::applyDisplacementField(Group& group, const DisplacementField& field)
	{
		if (attached != &group || !particles) return;
		LockScope scope(renderLock);
		if (!ensureKernels(driver)) return;
		const Kernels& k = g_kernels[driver];

		std::vector<GpuDomain> domains(field.nbDomains < DisplacementField::MAX_DOMAINS ? field.nbDomains : DisplacementField::MAX_DOMAINS);
		for (size_t i = 0; i < domains.size(); ++i)
		{
			const DisplacementField::Domain& s = field.domains[i];
			GpuDomain& d = domains[i];
			d.originRadiusSq[0] = s.origin.x; d.originRadiusSq[1] = s.origin.y; d.originRadiusSq[2] = s.origin.z; d.originRadiusSq[3] = s.radiusSq;
			for (int c = 0; c < 4; ++c) { d.row0[c] = s.rigid[c]; d.row1[c] = s.rigid[4 + c]; d.row2[c] = s.rigid[8 + c]; }
			d.axisShape[0] = s.axis.x; d.axisShape[1] = s.axis.y; d.axisShape[2] = s.axis.z; d.axisShape[3] = (float)s.shape;
			d.radialRadius[0] = s.radial.x; d.radialRadius[1] = s.radial.y; d.radialRadius[2] = s.radial.z; d.radialRadius[3] = s.originRadius;
			d.bandEdges[0] = s.innerOffset; d.bandEdges[1] = s.outerOffset; d.bandEdges[2] = s.lowHeight; d.bandEdges[3] = s.highHeight;
			d.pad[0] = d.pad[1] = d.pad[2] = d.pad[3] = 0.0f;
		}
		setBufferData(domainBuffer, domains);
		constants.capacity = capacity;
		constants.nbDomains = (unsigned int)domains.size();
		constants.fieldOffset[0] = field.offset.x; constants.fieldOffset[1] = field.offset.y; constants.fieldOffset[2] = field.offset.z;
		constants.fieldPreviousOffset[0] = field.previousOffset.x; constants.fieldPreviousOffset[1] = field.previousOffset.y; constants.fieldPreviousOffset[2] = field.previousOffset.z;

		g_currentConstants = &constants;
		driver->bindComputeBuffer(0, particles, irr::video::EHBT_COMPUTE);
		driver->bindComputeBuffer(6, domainBuffer, irr::video::EHBT_SHADER_RESOURCE);
		irr::video::SMaterial mat;
		mat.MaterialType = (irr::video::E_MATERIAL_TYPE)k.recentre;
		driver->setMaterial(mat);
		driver->dispatchComputeShaderBound(irr::core::vector3d<irr::u32>((capacity + UPDATE_THREADS - 1) / UPDATE_THREADS, 1, 1));
		driver->computeBarrierAll();
		driver->unbindComputeResources();
		g_currentConstants = NULL;

		// The CPU shadow is one frame behind; move it too so readers between ticks stay consistent.
		GroupParticleView v = group.acquireParticleView();
		for (size_t i = 0; i < v.nbParticles; ++i)
		{
			const Vector3D d = field.evaluate(v.positions[i]);
			v.positions[i] += d;
			v.oldPositions[i] += d;
		}
	}

	/////////////////////////
	// GpuResidencyDriver  //
	/////////////////////////

	GpuResidencyDriver::GpuResidencyDriver(irr::video::IVideoDriver* driver, IRRGpuGroupBackend::RenderLock renderLock) :
		driver(driver),
		renderLock(renderLock)
	{}

	GpuResidencyDriver::~GpuResidencyDriver()
	{
		releaseAll();
	}

	void GpuResidencyDriver::releaseAll()
	{
		for (std::map<const Group*, IRRGpuGroupBackend*>::iterator it = backends.begin(); it != backends.end(); ++it)
			delete it->second;
		backends.clear();
	}

	IRRGpuGroupBackend* GpuResidencyDriver::backendFor(const Group* group) const
	{
		std::map<const Group*, IRRGpuGroupBackend*>::const_iterator it = backends.find(group);
		return it == backends.end() ? NULL : it->second;
	}

	bool GpuResidencyDriver::wantsGpu(Group& group, bool resident) const
	{
		const GpuResidencyMode mode = group.getGpuResidencyMode();
		if (mode == GPU_RESIDENCY_FORCE_CPU) return false;
		if (mode == GPU_RESIDENCY_FORCE_GPU) return true;
		if (!GpuSimulationSettings::enabled) return false;
		// A still group is never stepped, so a GPU copy would stay empty and draw nothing.
		if (group.isStill()) return false;
		if (GpuSimulationSettings::forceAll) return true;
		const size_t cap = group.getCapacity();
		return resident ? cap >= GpuSimulationSettings::downgradeCapacity : cap >= GpuSimulationSettings::upgradeCapacity;
	}

	void GpuResidencyDriver::apply(System& system)
	{
		if (!driver || !system.isInitialized()) return;
		seen.clear();
		for (size_t i = 0; i < system.getNbGroups(); ++i)
		{
			Group* g = system.getGroup(i).get();
			if (!g) continue;
			seen.push_back(g);
			g->tickResidencyFrame();

			const bool resident = g->isGpuResident();
			const bool want = wantsGpu(*g, resident);
			if (want == resident) continue;
			if (g->getGpuResidencyMode() == GPU_RESIDENCY_AUTO && g->getFramesSinceResidencySwitch() < GpuSimulationSettings::minFramesBetweenSwitches) continue;

			if (!want)
			{
				g->setGpuBackend(NULL);
				continue;
			}

			GpuEligibility::Result r = GpuEligibility::check(*g, driver);
			if (!r.ok)
			{
				if (g->getGpuResidencyMode() == GPU_RESIDENCY_FORCE_GPU
					&& std::find(warnedIneligible.begin(), warnedIneligible.end(), g) == warnedIneligible.end())
				{
					warnedIneligible.push_back(g);
					const IRRGpuGroupBackend* const refused = backendFor(g);
					if (!refused || refused->getRefusal() != r.reason)
						SPK_LOG_WARNING("GpuResidencyDriver - group forced to GPU but not eligible: " << r.reason << " (logged once per group)");
				}
				continue;
			}
			IRRGpuGroupBackend*& backend = backends[g];
			if (!backend)
				backend = new IRRGpuGroupBackend(driver, renderLock);
			if (!g->setGpuBackend(backend))
				SPK_LOG_WARNING("GpuResidencyDriver - GPU attach failed, group stays on the CPU");
		}

		for (std::map<const Group*, IRRGpuGroupBackend*>::iterator it = backends.begin(); it != backends.end();)
		{
			bool alive = false;
			for (size_t i = 0; i < seen.size(); ++i) if (seen[i] == it->first) { alive = true; break; }
			if (alive) { ++it; continue; }
			delete it->second;
			it = backends.erase(it);
		}
		for (size_t i = 0; i < warnedIneligible.size();)
		{
			if (std::find(seen.begin(), seen.end(), warnedIneligible[i]) != seen.end()) { ++i; continue; }
			warnedIneligible[i] = warnedIneligible.back();
			warnedIneligible.pop_back();
		}
	}
}}
