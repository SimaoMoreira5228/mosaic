import MosaicCore.Proofs.ScalarStatic

namespace MosaicCore

def SRun (sigs : List Sig) (σ σ' : AState) (live : List Var) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task), SInv σ (s.vars ++ live) c → c.result = none →
    (∀ y ∈ rest.flatMap Task.vars, y ∈ live) →
      ∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧ SInv σ' live c' ∧
        c'.env = c.env ∧ c'.result = none ∧ c'.defers = c.defers

theorem step_run_skip (sigs : List Sig) (c : Config) (rest : List Task) :
    step sigs (c.withKs (Task.run .skip :: rest)) = some (c.withKs rest) := by
  simp [step, stepStmt, Config.withKs]

theorem step_run_seq (sigs : List Sig) (c : Config) (rest : List Task) (a b : Stmt) :
    step sigs (c.withKs (Task.run (.seq a b) :: rest)) =
      some (c.withKs (Task.run a :: Task.run b :: rest)) := by
  simp [step, stepStmt, Config.withKs]

theorem step_run_repeat_zero (sigs : List Sig) (c : Config) (rest : List Task) (body : Stmt) :
    step sigs (c.withKs (Task.run (.repeatN 0 body) :: rest)) = some (c.withKs rest) := by
  simp [step, stepStmt, Config.withKs]

theorem step_run_repeat_succ (sigs : List Sig) (c : Config) (rest : List Task) (body : Stmt)
    (n : Nat) :
    step sigs (c.withKs (Task.run (.repeatN (n + 1) body) :: rest)) =
      some (c.withKs (Task.run body :: Task.run (.repeatN n body) :: rest)) := by
  simp [step, stepStmt, Config.withKs]

theorem run_skip_s (sigs : List Sig) (σ : AState) (live : List Var) :
    SRun sigs σ σ live .skip := by
  intro c rest hI hres _
  exact ⟨c, Reaches.single (step_run_skip sigs c rest), by simpa [Stmt.vars] using hI, rfl, hres, rfl⟩

theorem run_seq_s (sigs : List Sig) (σ σ1 σ' : AState) (live : List Var) (a b : Stmt)
    (ha : SRun sigs σ σ1 (b.vars ++ live) a) (hb : SRun sigs σ1 σ' live b) :
    SRun sigs σ σ' live (.seq a b) := by
  intro c rest hI hres hrest
  obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ := ha c (Task.run b :: rest)
    (hI.mono fun y hy => by simp [Stmt.vars] at hy ⊢; exact hy) hres
    (fun y hy => by
      simp only [List.flatMap_cons, List.mem_append, Task.vars] at hy
      rcases hy with hy | hy
      · exact List.mem_append.mpr (Or.inl hy)
      · exact List.mem_append.mpr (Or.inr (hrest y hy)))
  obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ := hb c1 rest hI1 hres1 hrest
  exact ⟨c2, Reaches.step (step_run_seq sigs c rest a b) (Reaches.trans hr1 hr2), hI2,
    by rw [he2, he1], hres2, by rw [hde2, hde1]⟩

theorem run_repeat_s (sigs : List Sig) (live : List Var) (body : Stmt)
    (hbody : ∀ σ1 σ2, checkStmt sigs σ1 (body.vars ++ live) body = .ok σ2 →
      SRun sigs σ1 σ2 (body.vars ++ live) body) :
    ∀ (n : Nat) (σ σ' : AState), checkStmt sigs σ live (.repeatN n body) = .ok σ' →
      SRun sigs σ σ' live (.repeatN n body)
  | 0, σ, σ', h => by
    rw [repeat_zero_inv h]
    intro c rest hI hres _
    exact ⟨c, Reaches.single (step_run_repeat_zero sigs c rest body),
      hI.mono fun y hy => List.mem_append.mpr (Or.inr hy), rfl, hres, rfl⟩
  | n + 1, σ, σ', h => by
    obtain ⟨σ1, h1, h2⟩ := repeat_succ_inv h
    intro c rest hI hres hrest
    have hs : (Stmt.repeatN (n + 1) body).vars = body.vars := rfl
    obtain ⟨c1, hr1, hI1, he1, hres1, hde1⟩ := hbody σ σ1 h1 c (Task.run (.repeatN n body) :: rest)
      (hI.mono fun y hy => by
        rw [hs, List.mem_append]
        simp only [List.mem_append] at hy
        rcases hy with hy | hy | hy
        · exact Or.inl hy
        · exact Or.inl hy
        · exact Or.inr hy) hres
      (fun y hy => by
        simp only [List.flatMap_cons, List.mem_append, Task.vars] at hy
        rcases hy with hy | hy
        · exact List.mem_append.mpr (Or.inl hy)
        · exact List.mem_append.mpr (Or.inr (hrest y hy)))
    obtain ⟨c2, hr2, hI2, he2, hres2, hde2⟩ :=
      run_repeat_s sigs live body hbody n σ1 σ' h2 c1 rest hI1 hres1 hrest
    exact ⟨c2, Reaches.step (step_run_repeat_succ sigs c rest body n) (Reaches.trans hr1 hr2),
      hI2, by rw [he2, he1], hres2, by rw [hde2, hde1]⟩

end MosaicCore
