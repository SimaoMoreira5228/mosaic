import MosaicCore.Proofs.StmtOwn

namespace MosaicCore

def OldOK (m : Mem) (t : Ty) (old : Val) (n : Cnt) : Prop :=
  (old = .gone ∧ n = 0) ∨ (Owns m t old n ∧ t.hasLinear = false)

theorem OldOK.frame {m m' : Mem} {t : Ty} {old : Val} {n : Cnt} (h : OldOK m t old n)
    (hm : ∀ b, 0 < n b → m' b = m b) : OldOK m' t old n := by
  rcases h with h | ⟨h, hl⟩
  · exact Or.inl h
  · exact Or.inr ⟨Owns.frame h hm, hl⟩

theorem drop_old (sigs : List Sig) {c : Config} {t : Ty} {old : Val} {n : Cnt}
    (h : OldOK c.mem t old n) (hR : NoRefs c) (hle : ∀ b, n b ≤ 1) (K : List Task) :
    Reaches sigs (c.withKs (Task.dropVal old :: K)) ((c.withMem (c.mem.erase n)).withKs K) := by
  rcases h with ⟨rfl, rfl⟩ | ⟨h, hl⟩
  · rw [Mem.erase_zero]
    simpa using Reaches.single (step_dropVal_plain (sigs := sigs) c K .gone (by simp) (by simp) (by simp))
  · exact drop_ok sigs t old n c K h hR hle (by simpa using hl)

theorem assign_phases (sigs : List Sig) (c1 : Config) (cons : List Val) (nc : Cnt) (old : Val)
    (t : Ty) (nold : Cnt) (r : Ref) (w : Val) (m2 : Mem) (rest : List Task)
    (hcons : OwnsList c1.mem cons nc) (hR : NoRefs c1) (hle : ∀ b, (nc + nold) b ≤ 1)
    (hold : OldOK c1.mem t old nold)
    (hstore : ((c1.mem.erase nc).erase nold).write r w = some m2) :
    Reaches sigs (c1.withKs (cons.map Task.consumeVal ++ Task.dropVal old :: Task.storeVal r w ::
      rest)) ((c1.withMem m2).withKs rest) := by
  have h1 := consume_list_ok sigs cons nc c1 (Task.dropVal old :: Task.storeVal r w :: rest) hcons
    hR (fun b => by have := hle b; simp at this; omega)
  refine Reaches.trans h1 ?_
  have hold2 : OldOK (c1.withMem (c1.mem.erase nc)).mem t old nold :=
    hold.frame (fun b hb => by
      have := hle b
      simp at this
      simp [Mem.erase_apply]
      omega)
  have h2 := drop_old sigs hold2 (hR.erase nc) (fun b => by have := hle b; simp at this; omega)
    (Task.storeVal r w :: rest)
  refine Reaches.trans h2 ?_
  refine Reaches.step (step_storeVal _ rest r w m2 (by simpa [Mem.erase_erase] using hstore)) ?_
  exact Reaches.refl _

end MosaicCore
