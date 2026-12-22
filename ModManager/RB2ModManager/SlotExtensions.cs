using System.Collections.Generic;
using System.Linq;
using RB2ModCore;

namespace RB2ModManager;

internal static class SlotExtensions
{
	public static IEnumerable<int> Forms(this CharacterSlot slot)
	{
		return slot.Package.Forms.Select((FormInfo f) => f.Id);
	}
}
