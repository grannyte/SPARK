//////////////////////////////////////////////////////////////////////////////////
// SPARK particle engine														//
// Copyright (C) 2008-2013														//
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

#include <Windows.h>
#include <SPARK_Core.h>
#include "Rendering/Irrlicht/CSPKParticleSystemNode.h"
#include "Rendering\Irrlicht\SPK_IRR_Renderer.h"

namespace irr
{
namespace scene
{
	CSPKParticleSystemNode::CSPKParticleSystemNode(
		std::shared_ptr<ISceneManager> mgr,
		bool worldTransformed,
		bool initialize,
		s32 id) :
			irr::scene::ISceneNode(mgr,id),
			SPKSystem(SPK::System::create(initialize)),
			worldTransformed(worldTransformed),
			onlyWhenVisible(false),
			alive(true),
			lastUpdatedTime(0),
		renderPass(irr::scene::ESNRP_TRANSPARENT_EFFECT)
	{
		SPKSystem->enableAABBComputation(true); // as culling is enabled by default in Irrlicht
	}

	CSPKParticleSystemNode::CSPKParticleSystemNode(
		const SPK::Ref<SPK::System>& system,
		std::shared_ptr<ISceneManager> mgr,
		bool worldTransformed,
		s32 id) :
			irr::scene::ISceneNode(mgr,id),
			SPKSystem(system),
			worldTransformed(worldTransformed),
			onlyWhenVisible(false),
			alive(true),
			lastUpdatedTime(0),
		renderPass(irr::scene::ESNRP_TRANSPARENT_EFFECT)
	{
		if (SPKSystem == NULL)
		{
			SPK_LOG_ERROR("CSPKParticleSystemNode(const Ref<System>&,ISceneNode*,ISceneManager*,bool,s32) - The underlying system must not be NULL");
		}
	}

	CSPKParticleSystemNode::CSPKParticleSystemNode(
		const  std::shared_ptr<CSPKParticleSystemNode> system,
		std::shared_ptr<ISceneManager> newManager) :
			ISceneNode(NULL,NULL),
			worldTransformed(system->worldTransformed),
			onlyWhenVisible(system->onlyWhenVisible),
			alive(system->alive),
			lastUpdatedTime(0),
		renderPass(irr::scene::ESNRP_TRANSPARENT_EFFECT)
	{
		SPKSystem = SPK::SPKObject::copy(system->SPKSystem);

			rawParent = system->rawParent;
		if (newManager == NULL)
			newManager = system->SceneManager.lock();

		
		if (getParent() != NULL && !SPKSystem->isInitialized())
			SPK_LOG_WARNING("CSPKParticleSystemNode(const CSPKParticleSystemNode&,ISceneNode*,ISceneManager*) - A uninitialized system should have a NULL parent");
		
		cloneMembers(std::const_pointer_cast<CSPKParticleSystemNode>(system),newManager);

	}

	std::shared_ptr<ISceneNode> CSPKParticleSystemNode::clone(std::shared_ptr<ISceneNode> newParent, std::shared_ptr<ISceneManager> newManager)
	{
		auto nb =  std::make_shared<CSPKParticleSystemNode>(std::dynamic_pointer_cast<CSPKParticleSystemNode>(shared_from_this()),  newManager);
		if (rawParent != nullptr)
			rawParent->addChild(nb);
		return nb;
	}

	const core::aabbox3d<f32>& CSPKParticleSystemNode::getBoundingBox() const
    {
		BBox.MaxEdge = SPK::IRR::spk2irr(SPKSystem->getAABBMax());
		BBox.MinEdge = SPK::IRR::spk2irr(SPKSystem->getAABBMin());
        return BBox;
    }

	void CSPKParticleSystemNode::render()
	{
		const SPK::Ref<SPK::Renderer>* renderer = &SPKSystem->getGroup(0)->getRenderer();
		((const SPK::Ref<SPK::IRR::IRRRenderer>*)(renderer))->operator->()->callback->pos = getAbsolutePosition();
		SceneManager.lock()->getVideoDriver()->setTransform(video::ETS_WORLD, AbsoluteTransformation);
        SPKSystem->renderParticles();
	}

	void CSPKParticleSystemNode::OnRegisterSceneNode()
	{
		if (IsVisible && alive && !culled)
		{
			// registerNodeForRendering takes a non-const reference, so it needs an lvalue.
			std::shared_ptr<ISceneNode> self = std::dynamic_pointer_cast<ISceneNode>(shared_from_this());
			SceneManager.lock()->registerNodeForRendering(self, renderPass);
		}

       ISceneNode::OnRegisterSceneNode();
	}

	void CSPKParticleSystemNode::OnAnimate(u32 timeMs)
	{
		//tasks.run([this,timeMs] {
			ISceneNode::OnAnimate(timeMs);

			if (lastUpdatedTime == 0)
				lastUpdatedTime = timeMs - 10;
			if (!steppedByOwner)
				step((timeMs - lastUpdatedTime) * 0.001f);

			lastUpdatedTime = timeMs;
		//});
	}

	void CSPKParticleSystemNode::step(float seconds)
	{
			if (worldTransformed)
				updateAbsolutePosition();

			culled = false;
			if (cullWhenOutOfFrustum || maxUpdateDistanceSq >= 0.0f)
			{
				auto smgr = SceneManager.lock();
				const auto cam = smgr ? smgr->getActiveCamera() : nullptr;
				if (cam)
				{
					if (maxUpdateDistanceSq >= 0.0f)
						culled = (getAbsolutePosition() - cam->getAbsolutePosition()).getLengthSQ() > maxUpdateDistanceSq;
					if (!culled && cullWhenOutOfFrustum)
						culled = smgr->isCulled(std::dynamic_pointer_cast<ISceneNode>(shared_from_this()));
				}
			}

			if (!culled && (!onlyWhenVisible || IsVisible))
			{
				if (!gpuDriver && wantsGpuDriver())
					setGpuDriver(SPK::IRR::IRRGpuGroupBackend::getDefaultRenderLock());
				if (gpuDriver)
					gpuDriver->apply(*SPKSystem);
				updateCameraPosition();
				if (!SPKSystem->isAABBComputationEnabled() && AutomaticCullingState != EAC_OFF)
				{
					SPK_LOG_INFO("CSPKParticleSystemNode::OnAnimate(u32) - The culling is activated for the system but not the bounding box computation - BB computation is enabled");
					SPKSystem->enableAABBComputation(true);
				}

				alive = SPKSystem->updateParticles(seconds);
			}
	}

	bool CSPKParticleSystemNode::wantsGpuDriver() const
	{
		if (!gpuSimulationAllowed)
			return false;
		if (SPK::GpuSimulationSettings::enabled)
			return true;
		for (size_t i = 0; i < SPKSystem->getNbGroups(); ++i)
			if (SPKSystem->getGroup(i)->getGpuResidencyMode() == SPK::GPU_RESIDENCY_FORCE_GPU)
				return true;
		return false;
	}

	void CSPKParticleSystemNode::setGpuDriver(SPK::IRR::IRRGpuGroupBackend::RenderLock renderLock)
	{
		auto smgr = SceneManager.lock();
		irr::video::IVideoDriver* driver = smgr ? smgr->getVideoDriver() : NULL;
		if (!driver)
			return;
		gpuDriver.reset(new SPK::IRR::GpuResidencyDriver(driver, renderLock));
	}

	void CSPKParticleSystemNode::updateAbsolutePosition()
	{
		ISceneNode::updateAbsolutePosition();

		if (worldTransformed)
		{
			SPKSystem->getTransform().set(AbsoluteTransformation.pointer());
			AbsoluteTransformation.makeIdentity();
		}
	}

	void CSPKParticleSystemNode::updateCameraPosition() const
	{
		bool needed = false;
		for (size_t i = 0; i < SPKSystem->getNbGroups(); ++i)
			needed |= SPKSystem->getGroup(i)->isDistanceComputationEnabled() || SPKSystem->getGroup(i)->getParticleField();
		if (!needed)
			return;

		const auto camera = SceneManager.lock()->getActiveCamera();
		core::vector3df pos = camera->getAbsolutePosition();
		core::vector3df target = camera->getTarget();
		if (!worldTransformed)
		{
			core::matrix4 invTransform;
			AbsoluteTransformation.getInversePrimitive(invTransform);
			invTransform.transformVect(pos);
			invTransform.transformVect(target);
		}
		SPKSystem->setCameraPosition(SPK::IRR::irr2spk(pos));

		// An owner that places its field elsewhere than its group gives the view itself
		SPK::FieldView view;
		const core::vector3df forward = (target - pos).normalize();
		const double slope = std::tan(0.5 * camera->getFOV());
		for (int a = 0; a < 3; ++a)
		{
			view.eye[a] = (&pos.X)[a];
			view.forward[a] = (&forward.X)[a];
		}
		if (!camera->isOrthogonal() && forward.getLengthSQ() > 0.5f)
			view.halfAngle = std::atan(slope * std::sqrt(1.0 + double(camera->getAspectRatio()) * camera->getAspectRatio()));
		for (size_t i = 0; i < SPKSystem->getNbGroups(); ++i)
			if (SPKSystem->getGroup(i)->getParticleField())
				SPKSystem->getGroup(i)->getParticleField()->setCameraView(view);
	}
}}
