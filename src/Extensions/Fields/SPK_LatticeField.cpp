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

#include <algorithm>
#include <limits>
#include <ppl.h>

#include <SPARK_Core.h>
#include "Extensions/Fields/SPK_LatticeField.h"

namespace SPK
{
	namespace
	{
		const size_t CELLS_PER_RANGE = 4096;
		const double HALF_DIAGONAL = 0.8660254037844386;
		const size_t MOST_CELLS = 0xFFFFFFFFu;
	}

	LatticeField::LatticeField(float cellSide,float perCell,const Vector3D& velocity,float reach) :
		cellSide(1.0f),
		perCell(0.0f),
		velocity(velocity),
		reach(0.0f),
		driftedAt(0.0),
		bound(0),
		shown(),
		starts(1,0)
	{
		drifted[0] = drifted[1] = drifted[2] = 0.0;
		setCellSide(cellSide);
		setPerCell(perCell);
		setReach(reach);
	}

	LatticeField::LatticeField(const LatticeField& field) :
		ParticleField(field),
		cellSide(field.cellSide),
		perCell(field.perCell),
		velocity(field.velocity),
		reach(field.reach),
		driftedAt(field.driftedAt),
		bound(0),
		shown(),
		starts(1,0)
	{
		std::copy(field.drifted,field.drifted + 3,drifted);
	}

	void LatticeField::setCellSide(float cellSide)
	{
		if (cellSide > 0.0f)
			this->cellSide = cellSide;
		else
			SPK_LOG_WARNING("LatticeField::setCellSide(float) - The width of a cell must be greater than 0 - Call is ignored");
	}

	float LatticeField::getCellSide() const
	{
		return cellSide;
	}

	void LatticeField::setPerCell(float perCell)
	{
		if (!(perCell >= 0.0f && perCell <= static_cast<float>(MAX_PER_CELL)))
			SPK_LOG_WARNING("LatticeField::setPerCell(float) - A cell holds from 0 to 255 particles - The value is clamped");
		this->perCell = perCell >= 0.0f ? std::min(perCell,static_cast<float>(MAX_PER_CELL)) : 0.0f;
	}

	float LatticeField::getPerCell() const
	{
		return perCell;
	}

	void LatticeField::setVelocity(const Vector3D& velocity)
	{
		const double seconds = getClock() - driftedAt;
		drifted[0] += this->velocity.x * seconds;
		drifted[1] += this->velocity.y * seconds;
		drifted[2] += this->velocity.z * seconds;
		driftedAt = getClock();
		this->velocity = velocity;
	}

	const Vector3D& LatticeField::getVelocity() const
	{
		return velocity;
	}

	void LatticeField::setReach(float reach)
	{
		this->reach = std::max(reach,0.0f);
	}

	float LatticeField::getReach() const
	{
		return reach;
	}

	void LatticeField::listLayers(std::vector<Layer>& layers) const
	{
		Layer layer;
		layer.side = cellSide;
		layer.perCell = perCell;
		layer.outer = reach;
		const std::uint64_t key = getKey();
		layer.salt = LatticeLaw::latticeFold(static_cast<unsigned int>(key),static_cast<unsigned int>(key >> 32));
		const double seconds = getFrame().clock - driftedAt;
		layer.drift[0] = drifted[0] + velocity.x * seconds;
		layer.drift[1] = drifted[1] + velocity.y * seconds;
		layer.drift[2] = drifted[2] + velocity.z * seconds;
		layer.velocity = velocity;
		layers.push_back(layer);
	}

	void LatticeField::plan()
	{
		const FieldFrame& frame = getFrame();
		const FieldView& view = frame.view;
		const bool whole = view.halfAngle >= 1.5;
		shown.Cone.ForwardX = static_cast<float>(view.forward[0]);
		shown.Cone.ForwardY = static_cast<float>(view.forward[1]);
		shown.Cone.ForwardZ = static_cast<float>(view.forward[2]);
		shown.Cone.Cos = whole ? 0.0f : static_cast<float>(std::cos(view.halfAngle));
		shown.Cone.Sin = whole ? 0.0f : static_cast<float>(std::sin(view.halfAngle));
		shown.EyeX = static_cast<float>(view.eye[0] - frame.origin[0]);
		shown.EyeY = static_cast<float>(view.eye[1] - frame.origin[1]);
		shown.EyeZ = static_cast<float>(view.eye[2] - frame.origin[2]);
		shown.Clock = static_cast<float>(frame.clock);
		shown.Span = static_cast<float>(frame.span);

		layers.clear();
		boxes.clear();
		size_t nbCells = 0;
		bound = 0;
		listLayers(layers);
		for (size_t l = 0; l < layers.size(); ++l)
		{
			const Layer& layer = layers[l];
			if (!(layer.perCell > 0.0f && layer.outer > layer.inner))
				continue;
			// A cell is in when the ball round it touches the shell.
			const double span = layer.outer + HALF_DIAGONAL * layer.side;
			float corner[3];
			unsigned int index[3];
			size_t count[3];
			for (int a = 0; a < 3; ++a)
			{
				const double eye = view.eye[a] - layer.drift[a];
				const double first = std::ceil((eye - span) / layer.side - 0.5);
				const double last = std::floor((eye + span) / layer.side - 0.5);
				corner[a] = static_cast<float>(first * layer.side - eye);
				index[a] = static_cast<unsigned int>(static_cast<std::int64_t>(first));
				count[a] = last >= first ? static_cast<size_t>(last - first) + 1 : 0;
			}
			const size_t cells = count[0] * count[1] * count[2];
			if (cells == 0)
				continue;
			if (cells > MOST_CELLS - nbCells)
			{
				SPK_LOG_WARNING("LatticeField::plan() - The reach holds more cells than can be numbered - A layer is left out");
				continue;
			}
			const LatticeLaw::LatticeBox box = { corner[0],corner[1],corner[2],static_cast<float>(layer.side),
				index[0],index[1],index[2],layer.salt,
				static_cast<unsigned int>(count[0]),static_cast<unsigned int>(count[1]),static_cast<unsigned int>(count[2]),static_cast<unsigned int>(nbCells),
				layer.velocity.x,layer.velocity.y,layer.velocity.z,layer.perCell,
				static_cast<float>(layer.inner),static_cast<float>(layer.outer) };
			boxes.push_back(box);
			nbCells += cells;
			// Whole cells with their centre in the ball fit in the ball grown by half a diagonal.
			const double grown = span / layer.side + HALF_DIAGONAL;
			const size_t most = std::min(cells,static_cast<size_t>(4.18879020478639 * grown * grown * grown) + 1);
			bound += most * static_cast<size_t>(std::ceil(layer.perCell));
		}
		shown.NbBoxes = static_cast<unsigned int>(boxes.size());
		shown.NbCells = static_cast<unsigned int>(nbCells);
		found.resize((nbCells + CELLS_PER_RANGE - 1) / CELLS_PER_RANGE);
		starts.assign(1,0);
	}

	size_t LatticeField::getNbRanges() const
	{
		return found.size();
	}

	void LatticeField::search(size_t range)
	{
		std::vector<Cell>& cells = found[range];
		cells.clear();
		const size_t last = std::min(static_cast<size_t>(shown.NbCells),(range + 1) * CELLS_PER_RANGE);
		size_t at = range * CELLS_PER_RANGE;
		size_t b = std::upper_bound(boxes.begin(),boxes.end(),at,[](size_t cell,const LatticeLaw::LatticeBox& box) { return cell < box.FirstCell; }) - boxes.begin() - 1;
		for (; at < last; ++at)
		{
			if (b + 1 < boxes.size() && at >= boxes[b + 1].FirstCell)
				++b;
			const Cell cell = { b,LatticeLaw::latticeCell(shown.Cone,boxes[b],static_cast<unsigned int>(at) - boxes[b].FirstCell) };
			if (cell.cell.Count > 0)
				cells.push_back(cell);
		}
	}

	void LatticeField::gather()
	{
		starts.assign(1,0);
		for (size_t range = 0; range < found.size(); ++range)
		{
			size_t nb = starts.back();
			for (size_t i = 0; i < found[range].size(); ++i)
				nb += found[range][i].cell.Count;
			starts.push_back(nb);
		}
	}

	size_t LatticeField::getBound() const
	{
		return bound;
	}

	size_t LatticeField::getNbParticles() const
	{
		return starts.empty() ? 0 : starts.back();
	}

	void LatticeField::fill(const FieldParticles& particles) const
	{
		Concurrency::parallel_for((size_t)0,starts.size() - 1,[&](size_t range)
		{
			size_t at = starts[range];
			for (size_t i = 0; i < found[range].size(); ++i)
			{
				const LatticeLaw::LatticeCell& cell = found[range][i].cell;
				const LatticeLaw::LatticeBox& box = boxes[found[range][i].box];
				for (unsigned int index = 0; index < cell.Count; ++index, ++at)
				{
					const unsigned int key = LatticeLaw::latticeParticleKey(cell.Key,index);
					particles.positions[at] = Vector3D(shown.EyeX + LatticeLaw::latticePlace(cell.CornerX,box.Side,LatticeLaw::latticeDraw(key,1u)),
						shown.EyeY + LatticeLaw::latticePlace(cell.CornerY,box.Side,LatticeLaw::latticeDraw(key,2u)),
						shown.EyeZ + LatticeLaw::latticePlace(cell.CornerZ,box.Side,LatticeLaw::latticeDraw(key,3u)));
					particles.velocities[at] = Vector3D(box.VelocityX,box.VelocityY,box.VelocityZ);
					particles.ages[at] = shown.Clock;
					particles.lifeTimes[at] = std::numeric_limits<float>::max();
					particles.energies[at] = 1.0f;
					particles.keys[at] = key;
				}
			}
		});
	}
}
