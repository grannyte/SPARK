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

#ifndef H_SPK_IRR_GPUGROUPBACKEND
#define H_SPK_IRR_GPUGROUPBACKEND

#include <functional>
#include <map>
#include <string>
#include <vector>
#include "Rendering/Irrlicht/SPK_IRR_DEF.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptors.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuDescriptorCompiler.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuDraw.h"
#include "Rendering/Irrlicht/SPK_IRR_GpuField.h"
#include "Rendering/Irrlicht/SPK_IRR_Buffer.h"
#include "ComputeBuffer.h"

namespace SPK
{
namespace IRR
{
	class TrailData;

	/** @brief Decides whether a Group can be simulated by IRRGpuGroupBackend */
	struct SPK_IRR_PREFIX GpuEligibility
	{
		struct Result
		{
			bool ok;
			std::string reason;
		};

		/** @brief Checks every object of the group against the GPU catalogue and the driver's compute support */
		static Result check(const Group& group, irr::video::IVideoDriver* driver);
	};

	/**
	* @brief GPU simulation of one Group through the Irrlicht compute API
	*
	* Owned by GpuResidencyDriver; attached to a Group via Group::setGpuBackend.
	*/
	class SPK_IRR_PREFIX IRRGpuGroupBackend : public IGroupGpuBackend
	{
	public :

		typedef std::function<void(bool)> RenderLock;

		/**
		* @brief Constructor
		* @param driver : the video driver the kernels run on
		* @param renderLock : called with true before and false after any driver access from the update thread
		*/
		IRRGpuGroupBackend(irr::video::IVideoDriver* driver, RenderLock renderLock = RenderLock());
		virtual ~IRRGpuGroupBackend();

		virtual bool onAttach(Group& group);
		virtual void onDetach(Group& group);
		virtual void onGroupDestroyed(Group& group);
		virtual bool update(Group& group, float deltaTime, const GroupBirthPlan& births, bool& alive);
		virtual void render(Group& group);
		virtual bool fillsFields() const { return true; }
		virtual void computeAABB(const Group& group, Vector3D& AABBMin, Vector3D& AABBMax);
		virtual void applyDisplacementField(Group& group, const DisplacementField& field);
		virtual void displacePendingBirths(Group& group, const DisplacementField& field);
		virtual void pushManualBirths(Group& group);
		virtual void syncFromGpu(Group& group);

		/**
		* @brief Describes csLattice, for a field that only lists its own layers and so needs no kernel of its own
		* @param field : the field, which must outlive the description
		* @param desc : filled in
		*/
		static void describeLattice(const LatticeField& field, GpuFieldDesc& desc);

		/** @brief Why the last step sent the group back to the CPU, already logged; empty after an attachment */
		const std::string& getRefusal() const { return refusal; }

		/** @brief Compiles the kernels once per driver; false when the driver cannot run them */
		static bool ensureKernels(irr::video::IVideoDriver* driver);

		/** @brief Blocking read of the records drawn last tick (sorted when sorting is on), GpuRecordDesc::stride bytes each; for tests */
		bool debugReadRecords(std::vector<unsigned char>& out) const;

		/** @brief debugReadRecords for a renderer whose records are PartiCleVertice; false for any other */
		bool debugReadInstances(std::vector<PartiCleVertice>& out) const;

		/** @brief Blocking read of the collider grid after the last tick: cell starts and scatter cursors (start + count); for tests */
		bool debugReadGrid(std::vector<unsigned int>& starts, std::vector<unsigned int>& cursors) const;

		/** @brief Host bytes still held for the per-particle buffers and shadow vectors; for tests */
		size_t debugHostBytes() const;

		/** @brief One-line state of the host-copy release for diagnostics in tests */
		std::string debugHostState() const;

		/** @brief Lock every backend created without an explicit one uses (the engine's renderer mutex) */
		static void setDefaultRenderLock(const RenderLock& lock);
		static const RenderLock& getDefaultRenderLock();

		/** @brief Fused bitonic inner stages and multi-group grid scan (SparkSortFused/SparkGridScan.hlsl); same network, same integer sums. On by default */
		static void setFastKernels(bool enable);
		static bool getFastKernels();

		/** @brief Tick constants of the dispatch currently being issued (read by the shader callback) */
		struct TickConstants
		{
			float deltaTime;
			unsigned int capacity, tick, nbBorn, nbEmitters, nbModifiers, flags, groupSeed;
			float lifeTimeRange[2];
			float radii[2];
			float cameraPosition[3];
			float quadScaleAtlas[4];
			unsigned int enabledParamMask, nbManualBirths, indicesPerInstance;
			float lineLength;
			unsigned int sortSize, sortK, sortJ;
			float fieldOffset[3];
			unsigned int nbDomains;
			float fieldPreviousOffset[3];
			unsigned int nbEmissions, requestCapacity;
			unsigned int nbPreModifiers;
			float elasticity, cellSize;
			unsigned int nbTrailEmitters;
			float trailClock, maxPieceLength;
		};

		/** @brief The constants of the dispatch being issued on this thread, NULL outside one; for the callback of a GpuRecordDesc::compactKernel */
		static const TickConstants* getCurrentTick();

		enum FlagBits
		{
			FLAG_IMMORTAL = 1,
			FLAG_STILL = 2,
			FLAG_DISTANCE = 4,
			FLAG_HAS_INTERP = 8,
			FLAG_ATLAS = 16,
			FLAG_HAS_MODDATA = 32,
			FLAG_SORTING = 64,
		};

	private :

		struct PendingBirth
		{
			Vector3D position;
			Vector3D velocity;
			Ref<Zone> zone;
			Ref<Emitter> emitter;
			bool full;
			unsigned int nb;
		};

		irr::video::IVideoDriver* driver;
		RenderLock renderLock;
		Group* attached;
		bool discarding; // set by the destructor : detach without the blocking download
		GpuRecordDesc records;
		GpuFieldDesc fieldDesc;		/**< @brief makes the particles of a group with a field */
		unsigned int capacity;
		unsigned int tick;
		unsigned int lastStructureRevision;
		unsigned int lastEmitterRevision;
		std::string refusal;
		unsigned int groupSeed;
		bool hasInterpData;
		bool hasModData;
		bool countReadbackPending;
		bool shadowReadbackPending;

		irr::scene::ComputeBuffer<GpuParticle>* particles;
		irr::scene::ComputeBuffer<GpuInterpSlots>* interp;
		irr::scene::ComputeBuffer<GpuModifierData>* modData;
		irr::scene::ComputeBuffer<unsigned int>* deadStack;
		irr::scene::ComputeBuffer<unsigned int>* counters;
		irr::scene::ComputeBuffer<unsigned int>* instances;	/**< @brief records.stride bytes per record */
		irr::scene::ComputeBuffer<unsigned int>* indirectArgs;
		irr::scene::ComputeBuffer<GpuSortKey>* sortKeys;
		irr::scene::ComputeBuffer<unsigned int>* instancesSorted;
		irr::scene::ComputeBuffer<GpuDomain>* domainBuffer;
		irr::scene::ComputeBuffer<GpuForceDomain>* forceDomainBuffer;	/**< @brief only for a group with a DomainForce */
		unsigned int sortSize;
		irr::scene::ComputeBuffer<GpuEmitterDesc>* emitterBuffer;
		irr::scene::ComputeBuffer<GpuZoneDesc>* zoneBuffer;
		irr::scene::ComputeBuffer<GpuModifierDesc>* modifierBuffer;
		irr::scene::ComputeBuffer<GpuInterpolatorDesc>* interpolatorBuffer;
		irr::scene::ComputeBuffer<GpuGraphKey>* graphKeyBuffer;
		irr::scene::ComputeBuffer<unsigned int>* bornPrefixBuffer;
		irr::scene::ComputeBuffer<GpuBirthRequest>* manualBirthBuffer;
		irr::scene::ComputeBuffer<GpuEmissionDesc>* emissionBuffer;
		irr::scene::ComputeBuffer<GpuBirthEmission>* emissionRequests;
		irr::scene::ComputeBuffer<unsigned int>* emissionCounter;
		// Collision spatial hash grid, allocated only for a group carrying a Collider.
		irr::scene::ComputeBuffer<unsigned int>* cellCounts;
		irr::scene::ComputeBuffer<unsigned int>* cellStarts;
		irr::scene::ComputeBuffer<unsigned int>* cellList;
		irr::scene::ComputeBuffer<unsigned int>* gridBlockSums;
		// Trails, allocated only for a group drawn by an IRRTrailRenderer.
		irr::scene::ComputeBuffer<GpuTrailLink>* trailLinks;
		irr::scene::ComputeBuffer<unsigned int>* trailNext;
		irr::scene::ComputeBuffer<unsigned int>* trailHeads;
		irr::scene::ComputeBuffer<GpuTrailRow>* trailRowBuffer;
		irr::scene::ComputeBuffer<unsigned int>* trailEmitterBuffer;
		unsigned int emissionCapacity;
		bool emissionReadbackPending;
		bool emissionShadowReady;	/**< @brief emissionShadow holds read-back requests not yet delivered */
		std::vector<GpuBirthEmission> emissionShadow;
		std::vector<Group*> emissionTargets;	/**< @brief the targets the readback in flight was compiled against */

		GpuDescriptorSet descriptors;
		std::vector<PendingBirth> pendingBirths;
		// Sized only while the shadow readback is active; a 10M-capacity group must not pay for them.
		std::vector<GpuParticle> shadowParticles;
		std::vector<GpuInterpSlots> shadowInterp;
		std::vector<GpuModifierData> shadowModData;
		bool hostCopiesReleased;
		bool aabbValid;		/**< @brief false until a count readback carried a non-empty AABB */
		unsigned int countStaleTicks;	/**< @brief consecutive ticks the non-blocking count poll came back empty */
		Vector3D aabbMinCache;
		Vector3D aabbMaxCache;
		unsigned int countShadow[8];	/**< @brief [0] instances, [1] alive, [2..4]/[5..7] ordered-float AABB min/max */
		unsigned int emissionCountShadow[4];
		TickConstants constants;

		void releaseBuffers();
		bool allocateBuffers(Group& group);
		bool uploadFromGroup(Group& group);
		bool shadowActive(const Group& group) const;
		void releaseHostCopies();
		void unpackToGroup(Group& group, const GpuParticle* p, size_t np, const GpuInterpSlots* s, size_t ns, const GpuModifierData* m, size_t nm, std::vector<unsigned int>* moved = NULL);
		void packInterpSlot(Group& group, size_t particle, GpuInterpSlots& slots) const;
		void unpackInterpSlot(Group& group, size_t particle, const GpuInterpSlots& slots) const;
		void packModData(Group& group, size_t particle, GpuModifierData& data) const;
		void unpackModData(Group& group, size_t particle, const GpuModifierData& data) const;
		bool compileDescriptors(Group& group, const GroupBirthPlan& births, unsigned int& nbManual);
		void fillConstants(Group& group, float deltaTime, const GroupBirthPlan& births, unsigned int nbManual);
		/** @brief The trails of a group drawn by an IRRTrailRenderer, else NULL */
		TrailData* trailsOf(Group& group) const;
		void uploadTrails(Group& group);
		void compileTrailBirths(Group& group, std::vector<Vector3D>& lastPoints);
		void bindTrails();
		void bindCommon(irr::video::IVideoDriver* driver);
		void bindCollide();
		/** @brief Makes the particles of the group's field; false when its frame cannot be made here */
		bool dispatchField();
		void dispatchCollide(irr::s32 clearKernel, irr::s32 countKernel, irr::s32 prefixBlockKernel,
			irr::s32 prefixFinalKernel, irr::s32 scatterKernel, irr::s32 collideKernel, bool multiGroupScan = false);
		void dispatchEmissions(irr::s32 resetKernel, irr::s32 emitKernel);
		void deliverEmissions(Group& group);
		/** @brief Blocking read of last tick's cross-group requests into emissionShadow; caller holds the render lock */
		void collectEmissions();
		bool blockingDownload(Group& group);
		template<typename T> static void setBufferData(irr::scene::ComputeBuffer<T>* buffer, const std::vector<T>& data);
		template<typename T> static void setBufferData(irr::scene::ComputeBuffer<T>* buffer, const T* data, size_t nb);
		bool datasetModifierSlot(Group& group, const Modifier* modifier, unsigned int& slot) const;
	};

	/**
	* @brief Applies the residency policy to every group of a System and owns the backends
	*
	* One per CSPKParticleSystemNode; run from OnAnimate before the system update.
	*/
	class SPK_IRR_PREFIX GpuResidencyDriver
	{
	public :

		GpuResidencyDriver(irr::video::IVideoDriver* driver, IRRGpuGroupBackend::RenderLock renderLock = IRRGpuGroupBackend::RenderLock());
		~GpuResidencyDriver();

		/** @brief Attaches or detaches backends across every group of the system per the policy */
		void apply(System& system);

		/** @brief Detaches every group and destroys the backends */
		void releaseAll();

		/** @brief The backend attached to a group by this driver, or NULL */
		IRRGpuGroupBackend* backendFor(const Group* group) const;

	private :

		irr::video::IVideoDriver* driver;
		IRRGpuGroupBackend::RenderLock renderLock;
		std::map<const Group*, IRRGpuGroupBackend*> backends;
		std::vector<const Group*> seen;
		std::vector<const Group*> warnedIneligible; // forced-GPU groups already warned about

		bool wantsGpu(Group& group, bool resident) const;
	};
}}

#endif
