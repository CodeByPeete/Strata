#include "Editor.h"
#include "UI.h"

#include <algorithm>
#include <cmath>

namespace Strata
{
	void Editor::DrawProfiler(float dt)
	{
		const int capacity = int(m_FrameTimes.size());
		m_FrameTimes[m_SampleIndex] = dt * 1000;
		m_SampleIndex = (m_SampleIndex + 1) % capacity;
		m_SampleCount = std::min(capacity, m_SampleCount + 1);
		if (!m_ShowProfiler)
			return;

		ImGui::SetNextWindowPos({ 24, 76 }, ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowBgAlpha(0.96f);
		if (ImGui::Begin("Frame profiler", &m_ShowProfiler, ImGuiWindowFlags_AlwaysAutoResize))
		{
			auto sorted = m_FrameTimes;
			std::sort(sorted.begin(), sorted.begin() + m_SampleCount);
			const float p95 = sorted[int(std::ceil(m_SampleCount * 0.95)) - 1];
			ImGui::Text("Frame %.2f ms    p95 %.2f ms", dt * 1000, p95);
			ImGui::PushStyleColor(ImGuiCol_PlotLines, UI::Accent);
			ImGui::PlotLines("##Frame times", m_FrameTimes.data(), m_SampleCount,
				m_SampleCount == capacity ? m_SampleIndex : 0, nullptr, 0, std::max(16.67f, p95 * 1.2f), { 318, 64 });
			ImGui::PopStyleColor();
			ImGui::TextDisabled("CPU render submission   %.2f ms", SubmissionMs);
			ImGui::Separator();
			ImGui::Text("Instances    %u visible, %u culled", Stats.VisibleInstances, Stats.CulledInstances);
			ImGui::Text("Geometry     %u draws, %llu triangles", Stats.DrawCalls,
				static_cast<unsigned long long>(Stats.Triangles));
			ImGui::Text("Shadow       %u draws, %u instances", Stats.ShadowDrawCalls, Stats.ShadowInstances);
			ImGui::Text("Lights       %u directional, %u local", Stats.DirectionalLights, Stats.LocalLights);
			ImGui::Text("Bloom        %u levels", Stats.BloomLevels);
		}
		ImGui::End();
	}
}
