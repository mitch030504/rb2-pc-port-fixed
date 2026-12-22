using System.Collections.Generic;
using System.Linq;

namespace RB2ModCore;

public sealed record CharacterSlot(InstalledMod? Owner, PackageInfo Package, IReadOnlyList<IdIssue> Issues)
{
	public int Id => Package.Id;

	public bool FromGame
	{
		get
		{
			if (Owner != null)
			{
				return Owner.Source == ModSource.Game;
			}
			return true;
		}
	}

	public IssueLevel? Worst
	{
		get
		{
			if (Issues.Count != 0)
			{
				return Issues.Max((IdIssue i) => i.Level);
			}
			return null;
		}
	}
}
