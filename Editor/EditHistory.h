#pragma once

#include "Scene/Scene.h"

#include <deque>
#include <utility>

namespace Strata
{
	// Both desktop gestures and validated automation edits publish one snapshot.
	class EditHistory
	{
	public:
		bool IsDirty() const { return m_Revision != m_SavedRevision; }
		bool CanUndo() const { return !m_Undo.empty(); }
		bool CanRedo() const { return !m_Redo.empty(); }
		void MarkSaved() { m_SavedRevision = m_Revision; }

		void Record(const Scene& scene, EntityID selection)
		{
			m_Undo.push_back({ scene, selection, m_Revision });
			if (m_Undo.size() > 64)
				m_Undo.pop_front();
			m_Redo.clear();
			m_Revision = m_NextRevision++;
		}

		void Undo(Scene& scene, EntityID& selection) { Restore(scene, selection, m_Undo, m_Redo); }
		void Redo(Scene& scene, EntityID& selection) { Restore(scene, selection, m_Redo, m_Undo); }

	private:
		struct Snapshot
		{
			Scene Content;
			EntityID Selection;
			uint64_t Revision;
		};

		static void Exchange(Scene& scene, EntityID& selection, uint64_t& revision, Snapshot& previous)
		{
			using std::swap;
			swap(scene, previous.Content);
			swap(selection, previous.Selection);
			swap(revision, previous.Revision);
		}

		void Restore(Scene& scene, EntityID& selection, std::deque<Snapshot>& from, std::deque<Snapshot>& to)
		{
			if (from.empty())
				return;
			to.push_back(std::move(from.back()));
			from.pop_back();
			Exchange(scene, selection, m_Revision, to.back());
		}

		std::deque<Snapshot> m_Undo, m_Redo;
		uint64_t m_Revision = 0, m_SavedRevision = 0, m_NextRevision = 1;
	};
}
