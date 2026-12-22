using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

namespace RB2ModCore;

public static class ModUpdates
{
	public static async Task<List<ModUpdate>> Check(GameBananaClient client, GameInstall game, Func<GbInstall, bool> stillInstalled, Func<GbInstall, GbFile, CancellationToken, Task<bool>> installable, CancellationToken cancel = default(CancellationToken))
	{
		List<GbInstall> records = ModDownloads.Sources(game).Where(stillInstalled).ToList();
		if (records.Count == 0)
		{
			return new List<ModUpdate>();
		}
		Dictionary<int, List<GbFile>> files = await client.Files(records.Select((GbInstall r) => r.ModId), cancel).ConfigureAwait(continueOnCapturedContext: false);
		List<ModUpdate> updates = new List<ModUpdate>();
		foreach (IGrouping<(int, int), GbInstall> group in from r in records
			group r by (ModId: r.ModId, FileId: r.FileId))
		{
			GbInstall record = group.First();
			if (!files.TryGetValue(record.ModId, out List<GbFile> value))
			{
				continue;
			}
			foreach (GbFile file in from f in value
				where f.Id != record.FileId && f.Added > record.FileDate && f.Clean
				orderby f.Added descending
				select f)
			{
				if (!(await installable(record, file, cancel).ConfigureAwait(continueOnCapturedContext: false)))
				{
					continue;
				}
				foreach (GbInstall item in group)
				{
					updates.Add(new ModUpdate(item, file, file.Version));
				}
				break;
			}
		}
		return updates;
	}
}
