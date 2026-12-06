#include "LocationalEncounterZones.h"
#include <detours/Detours.h>

decltype(&LocationalEncounterZones::hk_GetEncounterZone) ptrGetEncounterZone;

typedef RE::BGSEncounterZone* (*GetEncounterZone_t)(RE::TESObjectREFR* This);

void LocationalEncounterZones::InstallHooks()
{
	logger::info("Installing TESObjectREFR::GetEncounterZone function hook\n\n");
	*(uintptr_t*)&ptrGetEncounterZone = Detours::X64::DetourFunction(REL::RelocationID(19797, 20202).address(), (uintptr_t)&hk_GetEncounterZone);
}

RE::BGSEncounterZone* LocationalEncounterZones::hk_GetEncounterZone(RE::TESObjectREFR* This)
{
	auto ret = (ptrGetEncounterZone)(This);
	if (!ret && This)
	{
		return GetSingleton()->GetEncounterZone(This);
	}
	return ret;
}

void LocationalEncounterZones::CacheEncounterZones()
{
	logger::info("Caching locations to encounter zones\n\n");
	std::lock_guard<std::shared_mutex> lk(dataLock);
	auto  dataHandler = RE::TESDataHandler::GetSingleton();
	auto& encounterZoneArray = dataHandler->GetFormArray<RE::BGSEncounterZone>();
	for (auto& encounterZone : encounterZoneArray)
	{
		logger::info("Encounter Zone {:X}", encounterZone->GetFormID());
		if (auto location = encounterZone->data.location)
		{
			if (auto name = location->GetName())
			{
				logger::info("	Has location {}", name);
			}
			else {
				logger::info("	Has location (unnamed)");
			}
			auto it = locationToEncounterZoneMap.find(location);
			if (it != locationToEncounterZoneMap.end()) {
				auto conflictingEncounterZone = (*it).second;
				logger::warn("		Encounter zone {:X} conflicts with {:X}", encounterZone->GetFormID(), conflictingEncounterZone->GetFormID());
				if (max(encounterZone->data.minLevel, encounterZone->data.maxLevel) > max(conflictingEncounterZone->data.minLevel, conflictingEncounterZone->data.maxLevel))
				{
					logger::info("			Replacing encounter zone due to higher level");
					locationToEncounterZoneMap.insert({ location, encounterZone });
				}
			}
			else {
				logger::info("		Inserting encounter zone for location");
				locationToEncounterZoneMap.insert({ location, encounterZone });
			}
		}
		else {
			logger::info("Had no linked location, ignoring");
		}
	}
	logger::info("Finished caching\n\n");
	dataLoaded.store(true, std::memory_order_release);
}

RE::BGSEncounterZone* LocationalEncounterZones::GetEncounterZone(RE::TESObjectREFR* This)
{
	if (!dataLoaded.load(std::memory_order_acquire))
	{
		return nullptr;
	}

	if (!This || This->IsDeleted() || This->IsDestroyed() ||
		(This->GetFormFlags() & RE::TESForm::RecordFlags::kStillLoading) != 0)
	{
		return nullptr;
	}

	if (!This->As<RE::Actor>())
	{
		return nullptr;
	}

	auto cell = This->GetParentCell();
	if (!cell)
	{
		return nullptr;
	}

	bool enableLog = false;
	{
		std::unique_lock<std::shared_mutex> lk(dataLock);
		enableLog = loggedForms.insert(This->GetFormID()).second;
	}

	if (enableLog) {
		auto        base = This->GetBaseObject();
		const char* name = (base && !base->IsDeleted() &&
							(base->GetFormFlags() & RE::TESForm::RecordFlags::kStillLoading) == 0) ?
		                       This->GetName() :
		                       nullptr;
		if (name && name[0] != '\0')
		{
			logger::info("\nActor {} ({:X})", name, This->GetFormID());
		}
		else {
			logger::info("\nActor {:X}", This->GetFormID());
		}
		if (cell->IsInteriorCell())
		{
			logger::info("In interior cell");
		}
	}

	if (auto location = This->GetCurrentLocation())
	{
		if (enableLog) {
			if (auto name = location->GetName())
			{
				logger::info("	Has location {}", name);
			}
			else {
				logger::info("	Has location (unnamed)");
			}
		}

		RE::BGSEncounterZone* zone = nullptr;
		{
			std::shared_lock<std::shared_mutex> lk(dataLock);
			auto                                it = locationToEncounterZoneMap.find(location);
			if (it != locationToEncounterZoneMap.end())
			{
				zone = it->second;
			}
		}

		if (zone)
		{
			if (enableLog) {
				logger::info("		Found encounter zone for location, returning");
			}
			return zone;
		}
		else {
			if (enableLog) {
				logger::info("		Could not find encounter zone for location");
			}
		}
	}
	else {
		if (enableLog) {
			logger::info("	Has no location");
		}
	}

	if (enableLog) {
		logger::info("Returning nothing");
	}
	return nullptr;
}