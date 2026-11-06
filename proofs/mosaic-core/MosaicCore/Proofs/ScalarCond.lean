import MosaicCore.Proofs.ScalarAssign

namespace MosaicCore

theorem SInv.allAvail {σ : AState} {L : List Var} {c : Config} (h : SInv σ L c) : AllAvail σ := by
  intro y i hl
  obtain ⟨a, hea⟩ := h.addr hl
  exact (h.vals y i a hl hea).1

theorem SInv.join_left {a b σ' : AState} {L : List Var} {c : Config} (h : SInv a L c)
    (hb : AllAvail b) (hj : joinStates a b = .ok σ') : SInv σ' L c := by
  obtain ⟨hk, _, hl⟩ := joinStates_struct hj
  refine h.refine hk fun y i' hy => ?_
  obtain ⟨ia, ib, h1, h2, h3⟩ := hl y i' hy
  obtain ⟨hty, _, hloans, hinit⟩ := joinInfo_props h3
  refine ⟨ia, h1, hty, ?_, fun l hl => ?_⟩
  · rw [hinit, h.allAvail y ia h1, hb y ib h2]; rfl
  · rw [hloans]; exact mem_unionLoans.mpr (Or.inl hl)

theorem SInv.join_right {a b σ' : AState} {L : List Var} {c : Config} (h : SInv b L c)
    (ha : AllAvail a) (hj : joinStates a b = .ok σ') : SInv σ' L c := by
  obtain ⟨hk, hk2, hl⟩ := joinStates_struct hj
  refine h.refine (hk.trans hk2.symm) fun y i' hy => ?_
  obtain ⟨ia, ib, h1, h2, h3⟩ := hl y i' hy
  obtain ⟨hty, hbty, hloans, hinit⟩ := joinInfo_props h3
  refine ⟨ib, h2, hty.trans hbty.symm, ?_, fun l hl => ?_⟩
  · rw [hinit, ha y ia h1, h.allAvail y ib h2]; rfl
  · rw [hloans]; exact mem_unionLoans.mpr (Or.inr hl)

theorem step_run_cond_var (sigs : List Sig) (c : Config) (rest : List Task) (x : Var)
    (t e : Stmt) (a : Addr) (n : Int) (hacc : accessRef (c.withKs rest) [] [] Mode.shared (.var x) =
      some ⟨a, []⟩) (hn : c.mem a = some (Val.int n)) :
    step sigs (c.withKs (Task.run (.cond (.var x) t e) :: rest)) =
      some (c.withKs (Task.run (if n != 0 then t else e) :: rest)) := by
  have hacc' := hacc
  simp only [Config.withKs] at hacc'
  simp [step, stepStmt, Config.withKs, hacc', Mem.read, hn, Val.getAt]

theorem run_cond_s (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var) (t e : Stmt)
    (hts : t.scalar = true) (hes : e.scalar = true)
    (hthen : ∀ a, checkStmt sigs σ live t = .ok a → SRun sigs σ a live t)
    (helse : ∀ b, checkStmt sigs σ live e = .ok b → SRun sigs σ b live e)
    (h : checkStmt sigs σ live (.cond (.var x) t e) = .ok σ') :
    SRun sigs σ σ' live (.cond (.var x) t e) := by
  obtain ⟨info, a, b, hinfo, ⟨i, hi0, _⟩, hty, hta, htb, hj⟩ := cond_inv h
  intro c rest hI hres hrest
  have hsame : info.root = x ∧ info.ty = i.ty := by
    cases hq : σ.lookup x with
    | none => simp [analyze, hq] at hinfo
    | some j =>
      simp only [analyze, hq, pure_ok] at hinfo
      subst hinfo
      simp only [] at hi0
      rw [hq] at hi0
      cases hi0
      exact ⟨rfl, rfl⟩
  have hi : σ.lookup x = some i := by rw [← hsame.1]; exact hi0
  have hty' : i.ty = Ty.int := hsame.2 ▸ hty
  obtain ⟨ad, hea⟩ := hI.addr hi
  obtain ⟨_, hk⟩ := hI.vals x i ad hi hea
  obtain ⟨n, hn⟩ : ∃ n, c.mem ad = some (Val.int n) := by
    rcases hk with ⟨_, k, hk⟩ | ⟨m, _, hh, _⟩
    · exact ⟨k, hk⟩
    · rw [hty'] at hh; cases m <;> cases hh
  have hfree : loansConflict σ live [] Mode.shared [⟨Root.frame x, []⟩] none = false := by
    unfold checkStmt at h
    simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok] at h
    obtain ⟨info', ha, _, _, _, _, _, hf, _⟩ := h
    rw [hinfo] at ha
    cases ha
    rw [analyze_var_ok hi] at hinfo
    cases hinfo
    simpa using hf
  have hIl : SInv σ live (c.withKs rest) := (hI.withKs rest).mono fun y hy =>
    List.mem_append.mpr (Or.inr hy)
  have hacc := access_var hIl.injective hIl.cover (by simp [hres]) (Cover.nil _ [])
    (H := []) (held := []) hea Mode.shared [] (fun y hy => hrest y (by simpa using hy)) hfree
  have s1 := step_run_cond_var sigs c rest x t e ad n hacc hn
  have hAa := check_avail sigs t σ live a hts hta hI.allAvail
  have hAb := check_avail sigs e σ live b hes htb hI.allAvail
  by_cases hnz : (n != 0) = true
  · rw [if_pos hnz] at s1
    obtain ⟨c', hr, hI', he, hres', hde'⟩ := hthen a hta c rest
      (hI.mono fun y hy => by
        simp only [Stmt.vars, Place.root, List.mem_append, List.mem_cons] at hy ⊢
        rcases hy with hy | hy
        · exact Or.inl (Or.inr (Or.inl hy))
        · exact Or.inr hy) hres hrest
    exact ⟨c', Reaches.step s1 hr, hI'.join_left hAb hj, he, hres', hde'⟩
  · rw [if_neg hnz] at s1
    obtain ⟨c', hr, hI', he, hres', hde'⟩ := helse b htb c rest
      (hI.mono fun y hy => by
        simp only [Stmt.vars, Place.root, List.mem_append, List.mem_cons] at hy ⊢
        rcases hy with hy | hy
        · exact Or.inl (Or.inr (Or.inr hy))
        · exact Or.inr hy) hres hrest
    exact ⟨c', Reaches.step s1 hr, hI'.join_right hAa hj, he, hres', hde'⟩

end MosaicCore
